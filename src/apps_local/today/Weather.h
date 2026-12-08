#pragma once
// Freestanding: WMO weather codes, as Open-Meteo reports them.
namespace weather {
enum class Sky : unsigned char { Clear, Partly, Cloudy, Fog, Rain, Storm };

inline Sky skyOf(int code) {
  if (code >= 95) return Sky::Storm;
  if (code >= 51) return Sky::Rain;
  if (code >= 45) return Sky::Fog;
  return code == 0 ? Sky::Clear : code <= 2 ? Sky::Partly : Sky::Cloudy;
}

inline const char* nameOf(int code) {
  if (code >= 95) return "Có dông";
  if (code >= 85) return "Mưa tuyết";
  if (code >= 80) return code == 82 ? "Mưa rào to" : "Mưa rào";
  if (code >= 71) return "Có tuyết";
  if (code >= 61) return code >= 65 ? "Mưa to" : code >= 63 ? "Mưa vừa" : "Mưa nhỏ";
  if (code >= 51) return "Mưa phùn";
  if (code >= 45) return "Sương mù";
  return code == 0 ? "Nắng" : code == 1 ? "Ít mây" : code == 2 ? "Có mây" : "Nhiều mây";
}

// US AQI bands, the two worst as one.
inline const char* airName(int aqi) {
  return aqi <= 50 ? "tốt" : aqi <= 100 ? "vừa" : aqi <= 150 ? "kém" : aqi <= 200 ? "xấu" : "độc";
}
inline bool needsMask(int aqi) { return aqi > 150; }
}  // namespace weather
