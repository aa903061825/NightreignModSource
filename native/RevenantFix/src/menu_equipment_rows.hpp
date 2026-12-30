#pragma once

namespace revenantfix::internal::equip_rows {
// MultiPlayerStatusDialog: the player list scrolls, the equipment list has
// three sets of ten slot descriptors. Do not grow the 32-element backing store.
constexpr int Rows = 3, Columns = 10;
struct Window {
  int first = 0;
  int count = 0;
  constexpr int ToCell(int memberCell) const {
    const int cell = memberCell - first * Columns;
    return count && memberCell >= 0 && memberCell < count * Columns &&
        cell >= 0 && cell < Rows * Columns ? cell : memberCell;
  }
  constexpr int ToMember(int row) const {
    return row >= 0 && row < Rows && first + row < count ? first + row : row;
  }
};
constexpr Window Resolve(int count, int listCount, int cells, int selected, int top) {
  if (count <= Rows || count > 6 || count != listCount || cells != Rows * Columns ||
      selected < 0 || selected >= count || top < 0 || top > count - Rows ||
      selected < top || selected >= top + Rows) return {};
  return {top, count};
}
}  // namespace revenantfix::internal::equip_rows
