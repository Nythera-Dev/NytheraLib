#include "core/files/metadata/cache.h"
#include "core/files/metadata/capabilities.h"
#include "core/files/metadata/extract.h"
#include "core/files/metadata/service.h"
#include "test_isolation.h"

#include <archive.h>
#include <archive_entry.h>
#include <chrono>
#include <exiv2/exiv2.hpp>
#include <format>
#include <fstream>
#include <future>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sqlite3.h>
#include <thread>

namespace {
  using namespace nythera::metadata;
  using namespace std::chrono_literals;
  namespace fs = std::filesystem;

  Extractors allExtractors() { return {documentExtractor(), mediaExtractor(), imageExtractor()}; }

  void write(const fs::path& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary);
    TEST_CHECK(out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())));
  }

  Values read(Service& service, Request request) {
    const auto client = service.addClient();
    std::optional<Values> values;
    service.submit(client, {std::move(request)}, [&](const Request&, Values result) {
      values = std::move(result);
    });
    const auto until = std::chrono::steady_clock::now() + 4s;
    while (!values && std::chrono::steady_clock::now() < until) {
      std::this_thread::sleep_for(2ms);
      service.dispatch();
    }
    service.removeClient(client);
    TEST_CHECK(values.has_value());
    return std::move(*values);
  }

  void makePdf(const fs::path& path) {
    std::string body = "%PDF-1.4\n";
    std::vector<std::size_t> offsets;
    for (const auto* object :
         {"<< /Type /Catalog /Pages 2 0 R >>",
          "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
          "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] >>",
          "<< /Title (Example PDF) /Author (Author) >>"}) {
      offsets.push_back(body.size());
      body += std::format("{} 0 obj\n{}\nendobj\n", offsets.size(), object);
    }
    const auto xref = body.size();
    body += "xref\n0 5\n0000000000 65535 f \n";
    for (auto offset : offsets)
      body += std::format("{:010} 00000 n \n", offset);
    body +=
        std::format("trailer\n<< /Root 1 0 R /Info 4 0 R /Size 5 >>\nstartxref\n{}\n%%EOF\n", xref);
    write(path, body);
  }

  void makeOffice(
      const fs::path& path,
      std::initializer_list<std::pair<const char*, std::string_view>> files
  ) {
    const std::unique_ptr<archive, decltype(&archive_write_free)> archive(
        archive_write_new(),
        archive_write_free
    );
    TEST_CHECK(archive_write_set_format_zip(archive.get()) == ARCHIVE_OK);
    TEST_CHECK(archive_write_open_filename(archive.get(), path.c_str()) == ARCHIVE_OK);
    for (const auto& [name, xml] : files) {
      const std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(
          archive_entry_new(),
          archive_entry_free
      );
      archive_entry_set_pathname(entry.get(), name);
      archive_entry_set_size(entry.get(), static_cast<la_int64_t>(xml.size()));
      archive_entry_set_filetype(entry.get(), AE_IFREG);
      archive_entry_set_perm(entry.get(), 0600);
      TEST_CHECK(archive_write_header(archive.get(), entry.get()) == ARCHIVE_OK);
      TEST_CHECK(
          archive_write_data(archive.get(), xml.data(), xml.size())
          == static_cast<la_ssize_t>(xml.size())
      );
    }
    TEST_CHECK(archive_write_close(archive.get()) == ARCHIVE_OK);
  }

  void extraction(const fs::path& root) {
    Service service(root / "extraction.sqlite3", {}, allExtractors());
    const auto text = root / "counts.txt";
    write(
        text,
        "one two\r\nthree\xC2\xA0"
        "four\rfive"
    );
    auto values =
        read(service, {text, "text/plain", {Role::Words, Role::Lines, Role::Title, Role::Owner}});
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Words)) == 5);
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Lines)) == 3);
    TEST_CHECK(!values.contains(Role::Title) && values.contains(Role::Owner));

    const auto image = root / "dimensions.png";
    g_autoptr(GdkPixbuf) pixels = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 3, 2);
    TEST_CHECK(pixels);
    gdk_pixbuf_fill(pixels, 0xff8800ff);
    TEST_CHECK(gdk_pixbuf_save(pixels, image.c_str(), "png", nullptr, nullptr));
    values = read(service, {image, "image/png", {Role::ImageDimensions}});
    TEST_CHECK(std::get<Dimensions>(values.at(Role::ImageDimensions)) == (Dimensions{3, 2}));
    TEST_CHECK(!values.contains(Role::ImageWidth));

    const auto photo = root / "photo.jpg";
    TEST_CHECK(gdk_pixbuf_save(pixels, photo.c_str(), "jpeg", nullptr, nullptr));
    auto picture = Exiv2::ImageFactory::open(photo.string());
    TEST_CHECK(picture);
    picture->exifData()["Exif.Photo.DateTimeOriginal"] = "2024:01:02 03:04:05";
    picture->exifData()["Exif.Image.Orientation"] = static_cast<std::uint16_t>(6);
    picture->writeMetadata();
    values = read(service, {photo, "image/jpeg", {Role::PhotoDate, Role::Orientation}});
    TEST_CHECK(values.contains(Role::PhotoDate));
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::PhotoDate)) == 1704164645);
    TEST_CHECK(values.contains(Role::Orientation));
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Orientation)) == 6);

    const auto pdf = root / "example.pdf";
    makePdf(pdf);
    values = read(service, {pdf, "application/pdf", {Role::Title, Role::Author, Role::Pages}});
    TEST_CHECK(std::get<std::string>(values.at(Role::Title)) == "Example PDF");
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Pages)) == 1);

    const auto odf = root / "example.odt";
    makeOffice(odf, {{"meta.xml", R"(<document-meta><meta><title>ODF</title>
      <document-statistic word-count="12" page-count="3"/></meta></document-meta>)"}});
    values =
        read(service, {odf, "application/vnd.oasis.opendocument.text", {Role::Title, Role::Words}});
    TEST_CHECK(std::get<std::string>(values.at(Role::Title)) == "ODF");
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Words)) == 12);

    const auto docx = root / "example.docx";
    makeOffice(
        docx,
        {{"docProps/core.xml", "<properties><title>OOXML</title></properties>"},
         {"docProps/app.xml",
          "<Properties><Pages>10</Pages><Company>Publisher</Company></Properties>"}}
    );
    values = read(
        service,
        {docx,
         "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
         {Role::Title, Role::Pages, Role::Publisher}}
    );
    TEST_CHECK(std::get<std::string>(values.at(Role::Publisher)) == "Publisher");
    TEST_CHECK(std::get<std::int64_t>(values.at(Role::Pages)) == 10);

    const auto wav = root / "tone.wav";
    constexpr char header[] = "RIFF$\x20\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0"
                              "\x00\x20\0\0\x00\x20\0\0\x01\0\x08\0"
                              "data\0\x20\0\0";
    write(wav, std::string(header, 44) + std::string(8192, '\x80'));
    values = read(service, {wav, "audio/x-wav", {Role::AudioCodec, Role::AudioDuration}});
    TEST_CHECK(std::get<std::string>(values.at(Role::AudioCodec)) == "pcm_u8");
    TEST_CHECK(std::get<double>(values.at(Role::AudioDuration)) == 1.0);
    const auto video = root / "example.y4m";
    write(video, "YUV4MPEG2 W4 H2 F25:1 Ip A1:1 C420jpeg\nFRAME\n" + std::string(12, '\x80'));
    values = read(
        service,
        {video, "video/x-yuv4mpeg", {Role::VideoDimensions, Role::FrameRate, Role::AspectRatio}}
    );
    TEST_CHECK(values.contains(Role::VideoDimensions));
    TEST_CHECK(std::get<Dimensions>(values.at(Role::VideoDimensions)) == (Dimensions{4, 2}));
    TEST_CHECK(values.contains(Role::FrameRate));
    TEST_CHECK(std::get<double>(values.at(Role::FrameRate)) == 25.0);
    TEST_CHECK(values.contains(Role::AspectRatio));
    TEST_CHECK(std::get<double>(values.at(Role::AspectRatio)) == 2.0);
  }

  void extractorSelection(const fs::path& root) {
    const auto pdf = root / "selection.pdf";
    makePdf(pdf);

    Service documentOnly(root / "document-only.sqlite3", {}, {documentExtractor()});
    auto values = read(documentOnly, {pdf, "application/pdf", {Role::Title, Role::Pages}});
    TEST_CHECK(std::get<std::string>(values.at(Role::Title)) == "Example PDF");

    Service noExtractors(root / "no-extractors.sqlite3", {}, {});
    values = read(noExtractors, {pdf, "application/pdf", {Role::Title, Role::Pages}});
    TEST_CHECK(values.empty());

    const auto png = root / "selection.png";
    g_autoptr(GdkPixbuf) pixels = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 3, 2);
    TEST_CHECK(pixels);
    gdk_pixbuf_fill(pixels, 0xff8800ff);
    TEST_CHECK(gdk_pixbuf_save(pixels, png.c_str(), "png", nullptr, nullptr));
    Service imageOnly(root / "image-only.sqlite3", {}, {imageExtractor()});
    values = read(imageOnly, {png, "image/png", {Role::ImageDimensions}});
    TEST_CHECK(std::get<Dimensions>(values.at(Role::ImageDimensions)) == (Dimensions{3, 2}));
    TEST_CHECK(supportsExtendedMetadata(pdf, "application/pdf", {documentExtractor()}));
    TEST_CHECK(!supportsExtendedMetadata(pdf, "application/pdf", {imageExtractor()}));
    TEST_CHECK(supportsExtendedMetadata(png, "image/png", {imageExtractor()}));
  }

  void extractorCacheIsolation(const fs::path& root) {
    const auto pdf = root / "cache-selection.pdf";
    const auto database = root / "extractor-selection.sqlite3";
    makePdf(pdf);
    const Request request{pdf, "application/pdf", {Role::Title, Role::Author}};
    {
      Service withDocument(database, {}, allExtractors());
      const auto values = read(withDocument, request);
      TEST_CHECK(std::get<std::string>(values.at(Role::Title)) == "Example PDF");
    }
    {
      Service withoutDocument(database, {}, {mediaExtractor(), imageExtractor()});
      const auto values = read(withoutDocument, request);
      TEST_CHECK(!values.contains(Role::Title));
      TEST_CHECK(!values.contains(Role::Author));
    }
  }

  void schedulingAndRevision(const fs::path& root) {
    const auto path = root / "revised.txt";
    const auto database = root / "metadata.sqlite3";
    write(path, "one");
    Request request{path, "text/plain", {Role::Words}};
    {
      Service service(database, {}, allExtractors());
      const auto first = service.addClient();
      const auto keep = service.addClient();
      int replies = 0;
      auto background = request;
      background.priority = Priority::Sort;
      service.submit(first, {background}, [&](const Request&, const Values&) {
        TEST_CHECK(false);
      });
      auto urgent = request;
      urgent.priority = Priority::Visible;
      service.submit(keep, {urgent, urgent}, [&](const Request&, Values result) {
        TEST_CHECK(std::get<std::int64_t>(result.at(Role::Words)) == 1);
        ++replies;
      });
      service.removeClient(first);
      const auto until = std::chrono::steady_clock::now() + 4s;
      while (!replies && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(2ms);
        service.dispatch();
      }
      TEST_CHECK(replies == 1);
    }
    // Replace with the same size and mtime. Identity and change time must reject the old result.
    const auto time = fs::last_write_time(path);
    const auto replacement = root / "replacement.txt";
    write(replacement, "a b");
    fs::last_write_time(replacement, time);
    fs::rename(replacement, path);
    {
      Service service(database, {}, allExtractors());
      TEST_CHECK(std::get<std::int64_t>(read(service, request).at(Role::Words)) == 2);
      request.scope = Scope::Never;
      TEST_CHECK(read(service, request).empty());
      service.clearCache();
    }
    sqlite3* handle = nullptr;
    TEST_CHECK(
        sqlite3_open_v2(database.c_str(), &handle, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK
    );
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(handle, sqlite3_close);
    sqlite3_stmt* raw = nullptr;
    TEST_CHECK(
        sqlite3_prepare_v2(handle, "SELECT count(*) FROM metadata", -1, &raw, nullptr) == SQLITE_OK
    );
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw,
        sqlite3_finalize
    );
    TEST_CHECK(sqlite3_step(raw) == SQLITE_ROW);
    TEST_CHECK(sqlite3_column_int(raw, 0) == 0);
  }

  void cacheEvictsLeastRecentlyUsed(const fs::path& root) {
    const auto file = root / "lru.sqlite3";
    constexpr auto limit = 96 * 1024;
    const Values payload{{Role::Title, std::string(25 * 1024, 'a')}};
    {
      Cache cache(file, limit);
      for (const auto* key : {"recently-reused", "oldest", "later"}) {
        cache.write(key, "revision", payload, cache.generation());
        TEST_CHECK(cache.read(key, "revision") == payload);
        std::this_thread::sleep_for(4ms);
      }
      TEST_CHECK(cache.read("recently-reused", "revision") == payload);
      std::this_thread::sleep_for(4ms);
      cache.write("newest", "revision", payload, cache.generation());
    }
    Cache reopened(file, limit);
    TEST_CHECK(!reopened.read("oldest", "revision"));
    TEST_CHECK(reopened.read("recently-reused", "revision") == payload);
    TEST_CHECK(reopened.read("newest", "revision") == payload);
    TEST_CHECK(fs::file_size(file) <= limit);
  }

  void cacheManagement(const fs::path& root) {
    const auto file = root / "managed.sqlite3";
    Cache cache(file);
    const auto info = [&](bool clear) {
      std::promise<Service::CacheInfo> reply;
      auto result = reply.get_future();
      cache.requestInfo(clear, [&](auto value) { reply.set_value(value); });
      TEST_CHECK(result.wait_for(4s) == std::future_status::ready);
      return result.get();
    };
    const auto empty = info(false);
    TEST_CHECK(empty.complete && empty.bytes == 0 && !fs::exists(file));
    const auto clearEmpty = info(true);
    TEST_CHECK(clearEmpty.complete && clearEmpty.bytes == 0 && !fs::exists(file));
    const Values payload{{Role::Title, std::string(48 * 1024, 'a')}};
    for (const auto* key : {"oldest", "recent"}) {
      cache.write(key, "revision", payload, cache.generation());
      TEST_CHECK(cache.read(key, "revision") == payload);
      std::this_thread::sleep_for(4ms);
    }
    const auto usage = info(false);
    TEST_CHECK(usage.complete && fs::file_size(file.string() + "-wal") > 0);
    TEST_CHECK(
        usage.bytes
        == fs::file_size(file)
            + fs::file_size(file.string() + "-wal")
            + fs::file_size(file.string() + "-shm")
    );
    cache.setBudget(72 * 1024);
    TEST_CHECK(info(false).bytes < usage.bytes);
    TEST_CHECK(!cache.read("oldest", "revision"));
    TEST_CHECK(cache.read("recent", "revision") == payload);

    const auto generation = cache.generation();
    const auto cleared = info(true);
    TEST_CHECK(cleared.complete && cleared.bytes > 0 && !cache.read("recent", "revision"));
    cache.write("stale", "revision", payload, generation);
    TEST_CHECK(!cache.read("stale", "revision"));

    const auto blocked = root / "blocked";
    write(blocked, "unrelated data");
    Service unavailable(blocked / "metadata.sqlite3", {}, allExtractors());
    std::promise<Service::CacheInfo> reply;
    auto result = reply.get_future();
    unavailable.requestCacheInfo(true, [&](auto value) { reply.set_value(value); });
    TEST_CHECK(result.wait_for(4s) == std::future_status::ready);
    TEST_CHECK(!result.get().complete && fs::file_size(blocked) == 14);
  }

  void cache(const fs::path& root) {
    const auto file = root / "cache.sqlite3";
    {
      Cache cache(file);
      const Values value{
          {Role::Words, std::int64_t{10}},
          {Role::VideoDuration, 1.5},
          {Role::Title, std::string("Title")},
          {Role::ImageDimensions, Dimensions{20, 12}}
      };
      cache.write("source", "first revision", value, cache.generation());
      TEST_CHECK(cache.read("source", "first revision") == value);
      TEST_CHECK(!cache.read("source", "different revision"));
    }
    {
      sqlite3* handle = nullptr;
      TEST_CHECK(
          sqlite3_open_v2(file.c_str(), &handle, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK
      );
      const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(handle, sqlite3_close);
      TEST_CHECK(
          sqlite3_exec(handle, "UPDATE metadata SET seen=0", nullptr, nullptr, nullptr) == SQLITE_OK
      );
    }
    Cache reopened(file);
    TEST_CHECK(!reopened.read("source", "first revision"));
  }
} // namespace

int main() {
  return nythera::test::runTest([] {
    nythera::test::ScopedTestEnv env({.prefix = "nythera-metadata"});
    extraction(env.work());
    extractorSelection(env.work());
    extractorCacheIsolation(env.work());
    schedulingAndRevision(env.work());
    cache(env.work());
    cacheEvictsLeastRecentlyUsed(env.work());
    cacheManagement(env.work());
  });
}
