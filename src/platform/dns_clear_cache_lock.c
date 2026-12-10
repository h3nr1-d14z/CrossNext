// Arduino-ESP32 3.3.11's NetworkManager::hostByName() calls lwIP's
// dns_clear_cache() without the TCPIP core lock, the first time it resolves a
// name after an interface gains or loses an address: so the first HTTPS
// request after Wi-Fi comes up. With CONFIG_LWIP_CHECK_THREAD_SAFETY that is
// an assert, and the reader panicked opening the OTA download (1.17.0, in
// sys_untimeout). Linked with --wrap=dns_clear_cache: every caller now holds
// the lock, taken here unless the caller already has it.
#include <lwip/dns.h>
#include <lwip/tcpip.h>

void __real_dns_clear_cache(void);

void __wrap_dns_clear_cache(void) {
  if (sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER)) {
    __real_dns_clear_cache();
    return;
  }
  LOCK_TCPIP_CORE();
  __real_dns_clear_cache();
  UNLOCK_TCPIP_CORE();
}
