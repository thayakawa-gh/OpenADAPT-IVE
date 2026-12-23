#ifndef ADAPT_IVE_PLOT_PLOTVIEW_H
#define ADAPT_IVE_PLOT_PLOTVIEW_H

#include <IVE/Plot/Plot.h>
#include <QDockWidget>
#include <QTimer>

class QSettings;
class QTabBar;
class QToolBar;

namespace adapt::ive
{
class PlotImageView;
class PlotView : public QDockWidget
{
	Q_OBJECT

public:
	explicit PlotView(QWidget* parent);
	void SetPlots(PlotResults plots, int index = -1);

	void RestoreWindowSettings(const QSettings& settings);
	void SaveWindowSettings(QSettings& settings) const;
	void RestoreFloatingSize();

Q_SIGNALS:
	void PlotSelected(const QString& node);

protected:
	bool event(QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;

private:
	void ShowPlot(int index);
	const QImage& CurrentImage() const;

	PlotResults m_plots;
	QTabBar* m_tabs;
	QToolBar* m_tools;
	PlotImageView* m_image;
	QAction* m_keep_floating;
	QSize m_floating_size{ 960, 720 };
	QTimer m_remember_size;
};
} // namespace adapt::ive

#endif
