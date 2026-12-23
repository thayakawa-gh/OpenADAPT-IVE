#include <IVE/Plot/PlotView.h>
#include <IVE/Widgets/FileDialogs.h>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QTableView>
#include <QGraphicsView>
#include <QGraphicsPixmapItem>
#include <QMessageBox>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QTabBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace adapt::ive
{
// 画像の拡大縮小と移動は表示だけに適用する。保存やコピーには常に生成時の解像度を使う。
class PlotImageView : public QGraphicsView
{
public:
	PlotImageView()
	{
		setScene(new QGraphicsScene(this));
		setRenderHint(QPainter::SmoothPixmapTransform);
		setDragMode(ScrollHandDrag);
		setTransformationAnchor(AnchorUnderMouse);
		setMinimumSize(240, 160);
	}
	void Fit()
	{
		m_fit = true;
		setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		fitInView(sceneRect(), Qt::KeepAspectRatio);
	}
	void Zoom(double factor)
	{
		m_fit = false;
		setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		const auto target = std::clamp(transform().m11() * factor, 0.05, 16.);
		scale(target / transform().m11(), target / transform().m11());
	}

protected:
	void resizeEvent(QResizeEvent* event) override
	{
		QGraphicsView::resizeEvent(event);
		if (m_fit)
			fitInView(sceneRect(), Qt::KeepAspectRatio);
	}
	void wheelEvent(QWheelEvent* event) override
	{
		Zoom(std::pow(1.2, event->angleDelta().y() / 120.));
		event->accept();
	}

private:
	bool m_fit = true;
};

namespace
{
// 画面に表示する行だけ文字列化する。系列の切り替えでは旧系列の集計表も破棄する。
class PlotTableModel : public QAbstractTableModel
{
public:
	void SetSeries(const PlotSeries& series)
	{
		beginResetModel();
		m_table.emplace(series);
		m_row = -1;
		endResetModel();
	}

	int rowCount(const QModelIndex& parent = {}) const override
	{
		return parent.isValid() || !m_table ? 0 : int(m_table->RowCount());
	}
	int columnCount(const QModelIndex& parent = {}) const override
	{
		return parent.isValid() || !m_table ? 0 : int(m_table->Columns().size());
	}
	QVariant headerData(int section, Qt::Orientation orientation, int role) const override
	{
		if (role == Qt::DisplayRole && orientation == Qt::Horizontal && m_table)
			return m_table->Columns().at(section);
		return QAbstractTableModel::headerData(section, orientation, role);
	}
	QVariant data(const QModelIndex& index, int role) const override
	{
		if (role != Qt::DisplayRole || !index.isValid())
			return {};
		if (index.row() != m_row)
		{
			m_cells = m_table->Row(index.row());
			m_row = index.row();
		}
		const auto& value = m_cells.at(index.column());
		if (value.typeId() == QMetaType::Double)
			return QString::number(value.toDouble(), 'g', 17);
		if (value.typeId() == QMetaType::QVariantList)
		{
			QStringList path;
			for (const auto& part : value.toList())
				path << part.toString();
			return "[" + path.join(", ") + "]";
		}
		return value;
	}

private:
	std::optional<PlotTable> m_table;
	mutable int m_row = -1;
	mutable QVariantList m_cells;
};

void ShowPlotData(QWidget* parent, PlotOutput plot)
{
	// ダイアログを開いた後に選択が変わっても、閲覧中の系列と入力Treeは保持する。
	PlotTableModel model;
	QDialog dialog(parent);
	dialog.setWindowTitle("Plot data — " + plot->node);
	auto layout = new QVBoxLayout(&dialog);
	auto series = new QComboBox;
	for (const auto& entry : plot->series)
		series->addItem(entry->node);
	layout->addWidget(series);
	auto table = new QTableView;
	table->setSelectionMode(QAbstractItemView::ContiguousSelection);
	table->setModel(&model);
	layout->addWidget(table);
	model.SetSeries(*plot->series.front());
	QObject::connect(series, &QComboBox::currentIndexChanged, &dialog, [&](int index)
		{
			model.SetSeries(*plot->series.at(index));
		});

	// 表計算ソフトに貼り付けられるよう、選択範囲を列名付きのタブ区切りでコピーする。
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close);
	auto copy = buttons->addButton("Copy selection", QDialogButtonBox::ActionRole);
	copy->setShortcut(QKeySequence::Copy);
	QObject::connect(copy, &QPushButton::clicked, &dialog, [&]
		{
			const auto selection = table->selectionModel()->selection();
			if (selection.isEmpty())
				return;
			const auto& range = selection.first();
			QStringList headings;
			for (int col = range.left(); col <= range.right(); ++col)
				headings << model.headerData(col, Qt::Horizontal, Qt::DisplayRole).toString();
			QString text = headings.join('\t');
			for (int row = range.top(); row <= range.bottom(); ++row)
			{
				QStringList fields;
				for (int col = range.left(); col <= range.right(); ++col)
					fields << model.index(row, col).data().toString();
				text += '\n' + fields.join('\t');
			}
			QApplication::clipboard()->setText(text);
		});
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	dialog.resize(820, 500);
	dialog.exec();
}
} // namespace

PlotView::PlotView(QWidget* parent)
	: QDockWidget("Plot View", parent)
{
	setObjectName("plotDock");
	auto panel = new QWidget;
	auto layout = new QVBoxLayout(panel);
	m_tabs = new QTabBar;
	m_tabs->setObjectName("plotTabs");
	m_tabs->setExpanding(false);
	m_tools = new QToolBar;
	m_image = new PlotImageView;
	layout->addWidget(m_tabs);
	layout->addWidget(m_tools);
	layout->addWidget(m_image, 1);
	setWidget(panel);

	connect(m_tabs, &QTabBar::currentChanged, this, [this](int index)
		{
			ShowPlot(index);
			if (index >= 0)
				Q_EMIT PlotSelected(m_plots[index]->node);
		});
	connect(m_tools->addAction("Fit"), &QAction::triggered, m_image, &PlotImageView::Fit);
	connect(m_tools->addAction("−"), &QAction::triggered, this, [this]
		{
			m_image->Zoom(1 / 1.25);
		});
	connect(m_tools->addAction("+"), &QAction::triggered, this, [this]
		{
			m_image->Zoom(1.25);
		});
	m_tools->addSeparator();
	connect(m_tools->addAction("Copy"), &QAction::triggered, this, [this]
		{
			QApplication::clipboard()->setImage(CurrentImage());
		});
	connect(m_tools->addAction("Save PNG…"), &QAction::triggered, this, [this]
		{
			// ダイアログ表示中に別のSceneが選ばれても、操作を始めた画像を保存する。
			const auto image = CurrentImage();
			const auto path = SaveFileDialog(this, "Save plot", "plot.png", "PNG (*.png)");
			if (!path.isEmpty() && !image.save(path, "PNG"))
				QMessageBox::warning(this, "Save plot", "Could not save the plot to " + path);
		});
	auto show_data = m_tools->addAction("Data…");
	show_data->setObjectName("plotData");
	connect(show_data, &QAction::triggered, this, [this]
		{
			ShowPlotData(this, m_plots.at(size_t(m_tabs->currentIndex())));
		});

	// Plotがまだなくても、Windowメニューから開いて配置を変更できるようにする。
	m_tools->addSeparator();
	m_keep_floating = m_tools->addAction("Keep floating");
	m_keep_floating->setObjectName("plotKeepFloating");
	m_keep_floating->setCheckable(true);
	m_keep_floating->setToolTip("Keep Plot View in a separate window. Uncheck to allow docking.");
	connect(m_keep_floating, &QAction::toggled, this, [this](bool keep)
		{
			setAllowedAreas(keep ? Qt::NoDockWidgetArea : Qt::AllDockWidgetAreas);
			if (keep && !isFloating())
				setFloating(true);
		});

	// ドッキングのアニメーション中は、まだフロート扱いのまま結合先の寸法に変化する。
	// 連続したリサイズが終わるのを待ち、途中で結合した場合は記録を取り消す。
	m_remember_size.setSingleShot(true);
	m_remember_size.setInterval(200);
	connect(&m_remember_size, &QTimer::timeout, this, [this]
		{
			if (isFloating() && isVisible() && windowState() == Qt::WindowNoState)
				m_floating_size = size();
		});
	connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating)
		{
			m_remember_size.stop();
			if (floating)
				RestoreFloatingSize();
		});
	ShowPlot(-1);
}

bool PlotView::event(QEvent* event)
{
	// Windowsのタイトルバーのダブルクリックは、ドッキング可能な領域の指定を経由しない。
	if (event->type() == QEvent::NonClientAreaMouseButtonDblClick && isFloating() && m_keep_floating->isChecked())
		return true;
	return QDockWidget::event(event);
}

void PlotView::resizeEvent(QResizeEvent* event)
{
	QDockWidget::resizeEvent(event);
	if (isFloating())
		m_remember_size.start();
}

void PlotView::RestoreFloatingSize()
{
	// 切り離した位置はQtに任せ、画面からはみ出す大きさだけを制限する。
	if (!isFloating())
		return;
	const auto available = screen()->availableGeometry().size();
	const auto frame = frameGeometry().size() - size();
	resize(m_floating_size.boundedTo(available - frame));
	m_remember_size.stop();
}

void PlotView::RestoreWindowSettings(const QSettings& settings)
{
	// 旧設定でフロートしていた場合は、レイアウトから復元された寸法を引き継ぐ。
	const QSize saved(settings.value("Window/plotFloatingWidth").toInt(), settings.value("Window/plotFloatingHeight").toInt());
	if (!saved.isEmpty())
		m_floating_size = saved;
	else if (isFloating())
		m_floating_size = size();
	m_keep_floating->setChecked(settings.value("Window/plotKeepFloating", false).toBool());
	RestoreFloatingSize();
}

void PlotView::SaveWindowSettings(QSettings& settings) const
{
	// リサイズ直後に終了した場合も、最後に表示していた寸法を保存する。
	const auto floating_size = isFloating() && windowState() == Qt::WindowNoState ? size() : m_floating_size;
	settings.setValue("Window/plotFloatingWidth", floating_size.width());
	settings.setValue("Window/plotFloatingHeight", floating_size.height());
	settings.setValue("Window/plotKeepFloating", m_keep_floating->isChecked());
}

void PlotView::SetPlots(PlotResults plots, int index)
{
	// ツリーからの選択をタブ操作として通知し直さない。同じSceneのDraw選択では拡大位置も維持する。
	const QSignalBlocker block(m_tabs);
	if (plots == m_plots)
	{
		if (index >= 0 && index != m_tabs->currentIndex())
		{
			m_tabs->setCurrentIndex(index);
			ShowPlot(index);
		}
		return;
	}
	m_plots = std::move(plots);
	while (m_tabs->count())
		m_tabs->removeTab(0);
	for (const auto& plot : m_plots)
	{
		const auto tab = m_tabs->addTab(QString(plot->node).replace("&", "&&"));
		QStringList details;
		for (const auto& series : plot->series)
			details << QString("%1 · %2 · %3 rows").arg(series->node, series->settings.style).arg(series->positions.size());
		m_tabs->setTabToolTip(tab, details.join('\n'));
	}
	if (index >= 0)
		m_tabs->setCurrentIndex(index);
	ShowPlot(m_tabs->currentIndex());
}

const QImage& PlotView::CurrentImage() const
{
	return m_plots.at(size_t(m_tabs->currentIndex()))->image;
}

void PlotView::ShowPlot(int index)
{
	for (auto action : m_tools->actions())
		if (action != m_keep_floating)
			action->setEnabled(index >= 0);
	m_image->scene()->clear();
	if (index >= 0)
	{
		auto item = m_image->scene()->addPixmap(QPixmap::fromImage(CurrentImage()));
		item->setTransformationMode(Qt::SmoothTransformation);
	}
	else
		m_image->scene()->addText("Select a Scene with a Plot.");
	m_image->setSceneRect(m_image->scene()->itemsBoundingRect());
	m_image->Fit();
}
} // namespace adapt::ive
