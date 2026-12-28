#pragma once

namespace speed {

constexpr int kNormal = 100;

struct Option {
  int percent;
  const char *label; // menu text
  const char *badge; // short form for the indicator
};

constexpr Option kOptions[] = {
    {25, "0.25\xC3\x97", "0.25\xC3\x97"},
    {50, "0.5\xC3\x97", "0.5\xC3\x97"},
    {kNormal, "Normal (1\xC3\x97)", "1\xC3\x97"},
    {150, "1.5\xC3\x97", "1.5\xC3\x97"},
    {200, "2\xC3\x97", "2\xC3\x97"},
};

inline const char *badge(int percent) {
  for (const Option &o : kOptions)
    if (o.percent == percent)
      return o.badge;
  return "";
}

} // namespace speed
