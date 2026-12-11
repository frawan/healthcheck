// Prayer times calculation (standard astronomical method, same maths as the PrayTimes.org library).
// Karachi method: Fajr and Isha at 18 degrees below the horizon. Asr: Hanafi (shadow factor 2).
// Results are start times, in minutes after local midnight. Not jamaat times.
#pragma once
#include <math.h>

struct PrayerDay { int fajr, sunrise, dhuhr, asr, maghrib, isha; };

namespace prayer {
static inline double rad(double d) { return d * M_PI / 180.0; }
static inline double deg(double r) { return r * 180.0 / M_PI; }
static inline double fix(double a, double b) { a = fmod(a, b); return a < 0 ? a + b : a; }

static inline double julian(int y, int m, int d) {
  if (m <= 2) { y -= 1; m += 12; }
  int A = y / 100, B = 2 - A + A / 4;
  return floor(365.25 * (y + 4716)) + floor(30.6001 * (m + 1)) + d + B - 1524.5;
}

static inline void sun(double jd, double& decl, double& eqt) {
  double D = jd - 2451545.0;
  double g = fix(357.529 + 0.98560028 * D, 360);
  double q = fix(280.459 + 0.98564736 * D, 360);
  double L = fix(q + 1.915 * sin(rad(g)) + 0.020 * sin(rad(2 * g)), 360);
  double e = 23.439 - 0.00000036 * D;
  double RA = fix(deg(atan2(cos(rad(e)) * sin(rad(L)), cos(rad(L)))) / 15, 24);
  decl = asin(sin(rad(e)) * sin(rad(L)));
  eqt = q / 15 - RA;
}
}  // namespace prayer

// lat/lng in degrees (east positive), tzHours e.g. 5 for Pakistan
static inline PrayerDay prayerTimes(int y, int m, int d, double lat, double lng, double tzHours,
                                    double fajrAngle = 18, double ishaAngle = 18, int asrFactor = 2) {
  using namespace prayer;
  double J = julian(y, m, d) - lng / (15 * 24);
  auto noon = [&](double t) { double de, eq; sun(J + t, de, eq); return fix(12 - eq, 24); };
  auto angleTime = [&](double angle, double t, bool before) {
    double de, eq; sun(J + t, de, eq);
    double v = deg(acos((-sin(rad(angle)) - sin(de) * sin(rad(lat))) / (cos(de) * cos(rad(lat))))) / 15;
    double n = noon(t);
    return before ? n - v : n + v;
  };
  auto asrTime = [&](double t) {
    double de, eq; sun(J + t, de, eq);
    double a = -deg(atan(1.0 / (asrFactor + tan(fabs(rad(lat) - de)))));
    return angleTime(a, t, false);
  };
  auto mins = [&](double h) { return (int)floor((h + tzHours - lng / 15) * 60 + 0.5); };
  PrayerDay p;
  p.fajr = mins(angleTime(fajrAngle, 5.0 / 24, true));
  p.sunrise = mins(angleTime(0.833, 6.0 / 24, true));
  p.dhuhr = mins(noon(12.0 / 24));
  p.asr = mins(asrTime(13.0 / 24));
  p.maghrib = mins(angleTime(0.833, 18.0 / 24, false));
  p.isha = mins(angleTime(ishaAngle, 18.0 / 24, false));
  return p;
}
