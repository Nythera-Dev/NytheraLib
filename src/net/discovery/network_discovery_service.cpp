#include "net/discovery/network_discovery_service.h"

#include "net/discovery/network_interfaces.h"

#include <utility>

namespace net::discovery {

  NetworkDiscoveryService::Providers NetworkDiscoveryService::defaultProviders() {
    return Providers{
        .readSystem = [] { return readNetworkSystemSnapshot(); },
        .runWsDiscovery = [](
                              const std::atomic<bool>& cancelToken,
                              const std::function<void(DiscoveryObservation)>& onObs
                          ) { return ::net::discovery::runWsDiscovery(cancelToken, onObs); },
        .runNmap = [](
                       const std::vector<AdapterInfo>& adapters,
                       const std::shared_ptr<std::atomic<bool>>& cancelToken,
                       const std::function<void(DiscoveryObservation)>& onObs
                   ) { return runNmapHostDiscovery(adapters, cancelToken, onObs); },
        .runAvahi = [](
                        const std::shared_ptr<std::atomic<bool>>& cancelToken,
                        const std::function<void(DiscoveryObservation)>& onObs
                    ) { return ::net::discovery::runAvahiDiscovery(cancelToken, onObs); },
        .isNmapAvailable = [] { return ::net::discovery::isNmapAvailable(); },
        .isAvahiAvailable = [] { return isAvahiBrowseAvailable(); },
    };
  }

  NetworkDiscoveryService::NetworkDiscoveryService(Providers providers)
      : m_providers(std::move(providers)) {
    if (!m_providers.readSystem)
      m_providers.readSystem = [] { return readNetworkSystemSnapshot(); };
    if (!m_providers.isNmapAvailable)
      m_providers.isNmapAvailable = [] { return ::net::discovery::isNmapAvailable(); };
    if (!m_providers.isAvahiAvailable)
      m_providers.isAvahiAvailable = [] { return isAvahiBrowseAvailable(); };
  }

  NetworkDiscoveryService::~NetworkDiscoveryService() {
    cancel();
    waitForIdle();
  }

  bool NetworkDiscoveryService::startRefresh() {
    std::scoped_lock threadLock(m_threadMutex);
    {
      std::scoped_lock lock(m_mutex);
      if (m_scanning)
        return false;
      m_scanning = true;
    }

    if (m_coordinatorThread.joinable())
      m_coordinatorThread.join();

    auto token = std::make_shared<std::atomic<bool>>(false);
    m_cancelToken = token;
    m_coordinatorThread = std::thread([this, token = std::move(token)] { runScan(token); });
    return true;
  }

  void NetworkDiscoveryService::cancel() {
    std::scoped_lock threadLock(m_threadMutex);
    if (m_cancelToken)
      m_cancelToken->store(true, std::memory_order_relaxed);
  }

  void NetworkDiscoveryService::waitForIdle() {
    std::thread toJoin;
    {
      std::scoped_lock threadLock(m_threadMutex);
      if (m_coordinatorThread.joinable())
        toJoin = std::move(m_coordinatorThread);
    }
    if (toJoin.joinable())
      toJoin.join();
  }

  bool NetworkDiscoveryService::isScanning() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_scanning;
  }

  NetworkDiscoverySnapshot NetworkDiscoveryService::snapshot() const {
    std::scoped_lock lock(m_mutex);
    return m_snapshot;
  }

  std::size_t NetworkDiscoveryService::subscribe(SnapshotCallback callback) {
    std::scoped_lock lock(m_subMutex);
    const std::size_t id = m_nextSubscriberId++;
    m_subscribers.emplace(id, std::move(callback));
    return id;
  }

  void NetworkDiscoveryService::unsubscribe(std::size_t id) {
    std::scoped_lock lock(m_subMutex);
    m_subscribers.erase(id);
  }

  void NetworkDiscoveryService::notifySubscribers(const NetworkDiscoverySnapshot& snap) const {
    std::vector<SnapshotCallback> callbacks;
    {
      std::scoped_lock lock(m_subMutex);
      callbacks.reserve(m_subscribers.size());
      for (const auto& [id, cb] : m_subscribers) {
        (void)id;
        if (cb)
          callbacks.push_back(cb);
      }
    }
    for (const auto& cb : callbacks)
      cb(snap);
  }

  void NetworkDiscoveryService::runScan(std::shared_ptr<std::atomic<bool>> cancelToken) {
    const NetworkSystemSnapshot system = m_providers.readSystem();
    const bool nmapAvail = m_providers.isNmapAvailable();
    const bool avahiAvail = m_providers.isAvahiAvailable();

    NetworkDiscoverySnapshot initialSnap;
    {
      std::scoped_lock lock(m_mutex);
      m_warnings = system.warnings;
      m_nmapAvailable = nmapAvail;
      m_avahiAvailable = avahiAvail;
      m_merger.reset(system.adapters);
      m_merger.addObservations(observationsFromSystemSnapshot(system));
      m_snapshot = m_merger.buildSnapshot(true, m_nmapAvailable, m_avahiAvailable, m_warnings);
      initialSnap = m_snapshot;
    }
    notifySubscribers(initialSnap);

    const auto onObservation = [this, &cancelToken](const DiscoveryObservation& obs) {
      if (cancelToken && cancelToken->load(std::memory_order_relaxed))
        return;
      NetworkDiscoverySnapshot updated;
      {
        std::scoped_lock lock(m_mutex);
        m_merger.addObservation(obs);
        m_snapshot = m_merger.buildSnapshot(true, m_nmapAvailable, m_avahiAvailable, m_warnings);
        updated = m_snapshot;
      }
      notifySubscribers(updated);
    };

    std::vector<std::string> wsdWarnings;
    std::vector<std::string> nmapWarnings;
    std::vector<std::string> avahiWarnings;

    std::thread wsdThread;
    if (m_providers.runWsDiscovery) {
      wsdThread = std::thread([&] {
        auto res = m_providers.runWsDiscovery(*cancelToken, onObservation);
        wsdWarnings = std::move(res.warnings);
      });
    }

    std::thread nmapThread;
    if (m_providers.runNmap) {
      nmapThread = std::thread([&] {
        auto res = m_providers.runNmap(system.adapters, cancelToken, onObservation);
        nmapWarnings = std::move(res.warnings);
      });
    }

    std::thread avahiThread;
    if (m_providers.runAvahi) {
      avahiThread = std::thread([&] {
        auto res = m_providers.runAvahi(cancelToken, onObservation);
        avahiWarnings = std::move(res.warnings);
      });
    }

    if (wsdThread.joinable())
      wsdThread.join();
    if (nmapThread.joinable())
      nmapThread.join();
    if (avahiThread.joinable())
      avahiThread.join();

    NetworkDiscoverySnapshot finalSnap;
    {
      std::scoped_lock lock(m_mutex);
      m_warnings.insert(m_warnings.end(), wsdWarnings.begin(), wsdWarnings.end());
      m_warnings.insert(m_warnings.end(), nmapWarnings.begin(), nmapWarnings.end());
      m_warnings.insert(m_warnings.end(), avahiWarnings.begin(), avahiWarnings.end());
      m_scanning = false;
      m_snapshot = m_merger.buildSnapshot(false, m_nmapAvailable, m_avahiAvailable, m_warnings);
      finalSnap = m_snapshot;
    }
    notifySubscribers(finalSnap);
  }

} // namespace net::discovery
