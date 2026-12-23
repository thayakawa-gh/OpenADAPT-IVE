#ifndef ADAPT_IVE_USERDATADIALOG_H
#define ADAPT_IVE_USERDATADIALOG_H

namespace adapt::ive
{
class MainWindow;
inline constexpr int RestartAfterLocationChange = 20;
// 起動時に保存先へアクセスできない場合は、移行操作を行わずに選び直す。
bool EditUserDataLocation(MainWindow* window);
} // namespace adapt::ive
#endif
