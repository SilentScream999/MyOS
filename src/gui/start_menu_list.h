#ifndef WYZAR_START_MENU_LIST_H
#define WYZAR_START_MENU_LIST_H

// Row-based viewport shared by painting, hit testing and navigation.
struct StartMenuList {
    int count, rows, first;
    int limit() const { return count>rows ? count-rows : 0; }
    int clamped() const { return first<0 ? 0 : first>limit() ? limit() : first; }
    int item(int row) const {
        int index=clamped()+row;
        return row>=0 && row<rows && index<count ? index : -1;
    }
    int scrolled(int delta) const {
        // Wheel and page deltas are small; normalize before moving.
        int next=clamped()+delta;
        return next<0 ? 0 : next>limit() ? limit() : next;
    }
};
#endif
