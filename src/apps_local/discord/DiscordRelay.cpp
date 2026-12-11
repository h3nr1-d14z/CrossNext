#include "DiscordRelay.h"

#if defined(SIMULATOR)
#include <cstdio>
#include <cstdlib>
#else
#include <SecureHttpClient.h>

#include "RelayRoots.h"
#include "apps_local/google/GoogleRoots.h"
#endif

namespace discord {
int relayRequest(const Config& config, const char* method, const std::string& path, const std::string& body,
                 std::string& answer, const size_t maxAnswer, const std::function<bool()>& shouldAbort) {
  const std::string url = config.url + path;
#if defined(SIMULATOR)
  // The simulator runs on a computer: curl stands in for the TLS client.
  (void)shouldAbort;
  const std::string dir = std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp";
  const std::string bodyFile = dir + "/crossnext-discord-body", outFile = dir + "/crossnext-discord-out";
  if (FILE* f = std::fopen(bodyFile.c_str(), "wb")) {
    std::fwrite(body.data(), 1, body.size(), f);
    std::fclose(f);
  }
  const std::string command = "curl -s -m 15 -o '" + outFile + "' -w '%{http_code}' -X " + method +
                              " -H 'Authorization: Bearer " + config.key + "' -H 'Content-Type: application/json'" +
                              (body.empty() ? "" : " --data-binary @'" + bodyFile + "'") + " '" + url + "'";
  int code = 0;
  if (FILE* p = popen(command.c_str(), "r")) {
    if (std::fscanf(p, "%d", &code) != 1) code = 0;
    pclose(p);
  }
  if (FILE* f = std::fopen(outFile.c_str(), "rb")) {
    char chunk[1024];
    for (size_t n; (n = std::fread(chunk, 1, sizeof(chunk), f)) > 0 && answer.size() < maxAnswer;) answer.append(chunk, n);
    std::fclose(f);
  }
  return code;
#else
  static const std::string roots = std::string(kIsrgRoots) + googlesync::kRoots;
  freeink::SecureHttpClient http;
  http.setCACert(roots.c_str());
  http.setTimeout(15000);
  http.setReuse(false);
  http.setUserAgent("CrossNext");
  if (!http.begin(url)) return 0;
  http.addHeader("Authorization", "Bearer " + config.key);
  http.addHeader("Accept", "application/json");
  if (!body.empty()) http.addHeader("Content-Type", "application/json");
  const int code = http.sendRequest(
      method, reinterpret_cast<const uint8_t*>(body.data()), body.size(),
      [&answer, maxAnswer](const uint8_t* data, size_t len) {
        if (answer.size() + len > maxAnswer) return false;
        answer.append(reinterpret_cast<const char*>(data), len);
        return true;
      },
      shouldAbort);
  return code > 0 ? code : 0;
#endif
}
}  // namespace discord
