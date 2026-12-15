#include "core/files/metadata/extract.h"

#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <charconv>
#include <fstream>
#include <libxml/parser.h>
#include <poppler-document.h>

namespace nythera::metadata {
  namespace {
    void count(Values& out, Role role, std::string_view value) {
      std::int64_t number = 0;
      const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
      if (parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && number >= 0)
        out.emplace(role, number);
    }
    void text(const std::string& path, GCancellable* cancel, Values& out) {
      std::ifstream input(path, std::ios::binary);
      if (!input)
        return;
      std::array<char, 65536> buffer{};
      std::string pending;
      std::int64_t words = 0;
      std::int64_t lines = 0;
      bool inWord = false;
      char last = 0;
      bool readAny = false;
      while (input.read(buffer.data(), buffer.size()) || input.gcount() > 0) {
        if (g_cancellable_is_cancelled(cancel))
          return;
        pending.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
        const char* cursor = pending.data();
        const char* end = cursor + pending.size();
        while (cursor < end) {
          const auto cp = *cursor ? g_utf8_get_char_validated(cursor, end - cursor) : 0U;
          if (cp == static_cast<gunichar>(-2))
            break;
          const bool valid = cp != static_cast<gunichar>(-1);
          const bool space = valid && (cp == 0 || g_unichar_isspace(cp));
          if (!space && !inWord)
            ++words;
          inWord = !space;
          if (*cursor == '\n' || (*cursor != '\n' && last == '\r'))
            ++lines;
          last = *cursor;
          readAny = true;
          cursor = valid ? g_utf8_next_char(cursor) : cursor + 1;
        }
        pending.erase(0, static_cast<std::size_t>(cursor - pending.data()));
      }
      if (input.bad() || g_cancellable_is_cancelled(cancel))
        return;
      if (!pending.empty() && !inWord)
        ++words;
      out.emplace(Role::Words, words);
      out.emplace(Role::Lines, lines + ((!pending.empty() || (readAny && last != '\n')) ? 1 : 0));
    }
    using XmlDocument = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;
    XmlDocument parseXml(std::string_view data) {
      return {
          xmlReadMemory(
              data.data(),
              static_cast<int>(data.size()),
              nullptr,
              nullptr,
              XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING
          ),
          xmlFreeDoc
      };
    }

    void pdfPublisher(PopplerDocument* document, Values& out) {
      g_autofree char* metadata = poppler_document_get_metadata(document);
      if (!metadata)
        return;
      const std::string_view data(metadata);
      if (data.size() > 1024 * 1024)
        return;
      const auto xml = parseXml(data);
      if (!xml || xml->intSubset || xml->extSubset)
        return;
      const auto inspect = [&](this const auto& self, xmlNode* node) -> void {
        for (; node && !out.contains(Role::Publisher); node = node->next) {
          if (node->type != XML_ELEMENT_NODE)
            continue;
          if (xmlStrEqual(node->name, BAD_CAST "publisher")) {
            auto* publisher = xmlNodeGetContent(node);
            if (publisher) {
              putText(out, Role::Publisher, reinterpret_cast<const char*>(publisher));
              xmlFree(publisher);
            }
          } else {
            self(node->children);
          }
        }
      };
      inspect(xmlDocGetRootElement(xml.get()));
    }

    void pdf(const std::string& path, const std::vector<Role>& roles, Values& out) {
      g_autofree char* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
      if (!uri)
        return;
      g_autoptr(GObject) document = G_OBJECT(poppler_document_new_from_file(uri, nullptr, nullptr));
      if (!document)
        return;
      auto* source = POPPLER_DOCUMENT(document);
      g_autofree char* title = poppler_document_get_title(source);
      g_autofree char* author = poppler_document_get_author(source);
      if (title)
        putText(out, Role::Title, title);
      if (author)
        putText(out, Role::Author, author);
      out.emplace(Role::Pages, poppler_document_get_n_pages(source));
      if (std::ranges::contains(roles, Role::Publisher))
        pdfPublisher(source, out);
    }
    void xmlMetadata(std::string_view data, Values& out) {
      const auto doc = parseXml(data);
      if (!doc || doc->intSubset || doc->extSubset)
        return;

      // Only the document properties nodes, and ODF's office:meta child, carry these tags.
      auto* root = xmlDocGetRootElement(doc.get());
      if (!root)
        return;
      for (auto* child = root->children; child; child = child->next) {
        if (child->type != XML_ELEMENT_NODE)
          continue;
        if (std::string_view(reinterpret_cast<const char*>(child->name)) == "meta") {
          root = child;
          break;
        }
      }
      for (auto* node = root->children; node; node = node->next) {
        if (node->type != XML_ELEMENT_NODE)
          continue;
        const std::string_view name(reinterpret_cast<const char*>(node->name));
        if (name == "document-statistic") {
          for (auto* attr = node->properties; attr; attr = attr->next) {
            const std::string_view key(reinterpret_cast<const char*>(attr->name));
            auto* value = xmlNodeListGetString(doc.get(), attr->children, 1);
            if (!value)
              continue;
            const std::string_view number(reinterpret_cast<const char*>(value));
            if (key == "page-count")
              count(out, Role::Pages, number);
            else if (key == "word-count")
              count(out, Role::Words, number);
            else if (key == "line-count")
              count(out, Role::Lines, number);
            xmlFree(value);
          }
          continue;
        }
        auto* value = xmlNodeGetContent(node);
        if (!value)
          continue;
        const std::string_view contents(reinterpret_cast<const char*>(value));
        if (name == "title")
          putText(out, Role::Title, contents);
        else if (name == "initial-creator" || (name == "creator" && !out.contains(Role::Author)))
          putText(out, Role::Author, contents);
        else if (name == "publisher" || name == "Company")
          putText(out, Role::Publisher, contents);
        else if (name == "Pages" || name == "Slides")
          count(out, Role::Pages, contents);
        else if (name == "Words")
          count(out, Role::Words, contents);
        else if (name == "Lines")
          count(out, Role::Lines, contents);
        xmlFree(value);
      }
    }
    void office(const std::string& path, GCancellable* cancel, Values& out) {
      const std::unique_ptr<archive, decltype(&archive_read_free)> reader(
          archive_read_new(),
          archive_read_free
      );
      if (!reader)
        return;
      archive_read_support_format_zip(reader.get());
      if (archive_read_open_filename(reader.get(), path.c_str(), 65536) != ARCHIVE_OK)
        return;
      archive_entry* entry = nullptr;
      unsigned found = 0;
      while (found < 2
             && !g_cancellable_is_cancelled(cancel)
             && archive_read_next_header(reader.get(), &entry) == ARCHIVE_OK) {
        const char* raw = archive_entry_pathname(entry);
        if (!raw)
          continue;
        const std::string_view name(raw);
        if (name != "meta.xml" && name != "docProps/core.xml" && name != "docProps/app.xml")
          continue;
        const auto size = archive_entry_size(entry);
        if (size <= 0 || size > 1024 * 1024)
          continue;
        std::string data(static_cast<std::size_t>(size), '\0');
        std::size_t offset = 0;
        while (offset < data.size() && !g_cancellable_is_cancelled(cancel)) {
          const auto bytes =
              archive_read_data(reader.get(), data.data() + offset, data.size() - offset);
          if (bytes <= 0)
            break;
          offset += static_cast<std::size_t>(bytes);
        }
        if (offset == data.size())
          xmlMetadata(data, out);
        if (name == "meta.xml")
          break;
        ++found;
      }
    }
    enum class DocumentMetadataType { Unsupported, Pdf, Office, Text };

    DocumentMetadataType documentMetadataType(const std::string& mime) {
      if (mime == "application/pdf")
        return DocumentMetadataType::Pdf;
      if (mime.starts_with("application/vnd.oasis.opendocument.")
          || mime.starts_with("application/vnd.openxmlformats-officedocument.")
          || mime.starts_with("application/vnd.ms-word.")
          || mime.starts_with("application/vnd.ms-excel.")
          || mime.starts_with("application/vnd.ms-powerpoint."))
        return DocumentMetadataType::Office;
      if (mime.starts_with("text/") || g_content_type_is_a(mime.c_str(), "text/plain"))
        return DocumentMetadataType::Text;
      return DocumentMetadataType::Unsupported;
    }

    void extractDocument(
        const std::string& path,
        const std::string& mime,
        const std::vector<Role>& roles,
        GCancellable* cancel,
        Values& out
    ) {
      if (!requested(roles, Role::Title, Role::Lines))
        return;
      switch (documentMetadataType(mime)) {
      case DocumentMetadataType::Pdf:
        pdf(path, roles, out);
        break;
      case DocumentMetadataType::Office:
        office(path, cancel, out);
        break;
      case DocumentMetadataType::Text:
        if (std::ranges::contains(roles, Role::Words) || std::ranges::contains(roles, Role::Lines))
          text(path, cancel, out);
        break;
      case DocumentMetadataType::Unsupported:
        break;
      }
    }

  } // namespace

  const Extractor& documentExtractor() {
    static constexpr Extractor descriptor{
        "document",
        [](const std::string& mime) {
          return documentMetadataType(mime) != DocumentMetadataType::Unsupported;
        },
        extractDocument
    };
    return descriptor;
  }
} // namespace nythera::metadata
