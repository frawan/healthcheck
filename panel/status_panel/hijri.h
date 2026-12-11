// Start of each Hijri month (Umm al-Qura calendar), as days since 1 Jan 1970.
// Made with the hijridate package; covers 1446-1460 AH (mid 2024 to 2039).
#pragma once
#include <stdint.h>
static const int HIJRI_FIRST_YEAR = 1446;
static const int HIJRI_LAST_YEAR = 1460;
static const uint16_t HIJRI_MONTH_START[] = {
  19911, 19940, 19970, 20000, 20030, 20059, 20089, 20119, 20148, 20177, 20207, 20236,
  20265, 20295, 20324, 20354, 20384, 20414, 20443, 20473, 20502, 20532, 20561, 20591,
  20620, 20649, 20679, 20708, 20738, 20768, 20797, 20827, 20857, 20886, 20916, 20945,
  20975, 21004, 21033, 21063, 21092, 21122, 21151, 21181, 21211, 21240, 21270, 21300,
  21329, 21359, 21388, 21418, 21447, 21476, 21506, 21535, 21565, 21594, 21624, 21654,
  21683, 21713, 21743, 21772, 21802, 21831, 21860, 21890, 21919, 21949, 21978, 22008,
  22037, 22067, 22097, 22127, 22156, 22186, 22215, 22244, 22274, 22303, 22333, 22362,
  22392, 22421, 22451, 22481, 22511, 22540, 22569, 22599, 22628, 22658, 22687, 22717,
  22746, 22775, 22805, 22835, 22865, 22894, 22924, 22953, 22983, 23012, 23042, 23071,
  23101, 23130, 23159, 23189, 23219, 23248, 23278, 23307, 23337, 23367, 23396, 23426,
  23455, 23485, 23514, 23543, 23573, 23602, 23632, 23661, 23691, 23721, 23751, 23780,
  23810, 23839, 23869, 23898, 23927, 23957, 23986, 24015, 24045, 24075, 24104, 24134,
  24164, 24194, 24223, 24253, 24282, 24311, 24341, 24370, 24399, 24429, 24459, 24488,
  24518, 24548, 24578, 24607, 24637, 24666, 24695, 24725, 24754, 24783, 24813, 24843,
  24872, 24902, 24932, 24961, 24991, 25020, 25050, 25079, 25109, 25138, 25167, 25197,
  25227,
};

static const char* HIJRI_MONTH[12] = {"Muharram", "Safar", "Rabi I", "Rabi II", "Jumada I", "Jumada II",
                                      "Rajab", "Shaban", "Ramzan", "Shawwal", "Zul Qadah", "Zul Hijjah"};

// Days since 1 Jan 1970 for a Gregorian date.
static inline long civilDay(int y, int m, int d) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

// First day (days since 1970) of Hijri month m of year y, or -1 outside the table.
// adj moves the calendar: -1 = one day after Saudi (common in Pakistan).
static inline long hijriMonthStart(int y, int m, int adj) {
  if (y < HIJRI_FIRST_YEAR || y > HIJRI_LAST_YEAR || m < 1 || m > 12) return -1;
  return (long)HIJRI_MONTH_START[(y - HIJRI_FIRST_YEAR) * 12 + (m - 1)] - adj;
}

// Hijri date for a day (days since 1970). Returns false outside the table.
static inline bool hijriFromDay(long day, int adj, int& y, int& m, int& d) {
  long k = day + adj;
  const int n = (HIJRI_LAST_YEAR - HIJRI_FIRST_YEAR + 1) * 12;
  if (k < HIJRI_MONTH_START[0] || k >= HIJRI_MONTH_START[n]) return false;
  int i = 0;
  while (i + 1 <= n && HIJRI_MONTH_START[i + 1] <= k) i++;
  y = HIJRI_FIRST_YEAR + i / 12;
  m = i % 12 + 1;
  d = (int)(k - HIJRI_MONTH_START[i]) + 1;
  return true;
}
