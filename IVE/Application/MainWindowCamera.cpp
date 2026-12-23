#include <IVE/Application/MainWindow.h>
#include <IVE/Widgets/PropertySpinBox.h>
#include <Renderer/Core/Renderer.h>
#include <QApplication>
#include <QCheckBox>
#include <QDockWidget>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkRenderer.h>
#include <cmath>
#include <numbers>

namespace adapt::ive
{

void MainWindow::SetupCameraDock()
{
	auto dock = new QDockWidget("Camera Property", this);
	dock->setObjectName("cameraDock");
	auto panel = new QWidget(dock);
	auto grid = new QGridLayout(panel);
	grid->setAlignment(Qt::AlignTop);
	auto orthogonal = new QRadioButton("Orthogonal", panel);
	auto spherical = new QRadioButton("Spherical", panel);
	orthogonal->setChecked(true);
	orthogonal->setToolTip("Edit the camera position as X, Y, Z offsets from the focal point.");
	spherical->setToolTip("Edit distance R and polar angles theta/phi in degrees around the focal point. This changes the coordinate display, not the camera projection.");
	spherical->setObjectName("cameraSpherical");
	orthogonal->setObjectName("cameraOrthogonal");
	grid->addWidget(orthogonal, 1, 0);
	grid->addWidget(spherical, 1, 1);
	auto coordinates = new QLabel("Relative X / Y / Z", panel);
	grid->addWidget(new QLabel("Focal X / Y / Z", panel), 0, 0);
	grid->addWidget(coordinates, 2, 0);
	grid->addWidget(new QLabel("Scale / Roll / Angle", panel), 3, 0);
	std::array<QDoubleSpinBox*, 9> values{};
	for (int i = 0; i < values.size(); ++i)
	{
		auto value = new PropertySpinBox(panel);
		value->setDecimals(9);
		value->setRange(-1e15, 1e15);
		value->setKeyboardTracking(false);
		value->setMinimumWidth(65);
		value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		value->setObjectName("cameraValue_" + QString::number(i));
		value->setToolTip(i < 3 ? "Camera position relative to the focal point: X/Y/Z or R/theta/phi, according to the selected mode."
								: "Focal point in world X/Y/Z coordinates, using the same units as your data.");
		values[i] = value;
		grid->addWidget(value, i < 3 ? 2 : i < 6 ? 0
												 : 3,
			i % 3 + 1);
	}
	values[6]->setMinimum(1e-9);
	values[8]->setRange(.01, 179);
	values[6]->setToolTip("Parallel scale");
	values[7]->setToolTip("Roll (degrees)");
	values[8]->setToolTip("View angle (degrees)");
	for (int column = 1; column <= 3; ++column)
		grid->setColumnStretch(column, 1);
	// 注視点に対する相対位置を編集する。モード変更は表示だけを変え、カメラを動かさない。
	auto updating = std::make_shared<bool>(false);
	auto update = [this, values, spherical, coordinates, updating]
	{
		if (!m_renderer || *updating)
			return;
		*updating = true;
		const auto position = m_renderer->GetCameraPosition();
		const auto focal = m_renderer->GetFocalPoint();
		const double x = position[0] - focal[0], y = position[1] - focal[1], z = position[2] - focal[2];
		const double distance = std::hypot(x, y, z);
		std::array<double, 9> current{ x, y, z, focal[0], focal[1], focal[2],
			m_renderer->GetParallelScale(), m_renderer->GetRoll(), m_renderer->GetViewAngle() };
		if (spherical->isChecked())
		{
			current[0] = distance;
			current[1] = distance > 0 ? std::acos(std::clamp(z / distance, -1., 1.)) * 180 / std::numbers::pi : 0;
			current[2] = std::atan2(y, x) * 180 / std::numbers::pi;
		}
		coordinates->setText(spherical->isChecked() ? "R / θ / φ (degrees)" : "Relative X / Y / Z");
		for (int i = 0; i < values.size(); ++i)
		{
			QSignalBlocker blocker(values[i]);
			values[i]->setValue(current[i]);
		}
		*updating = false;
	};
	connect(spherical, &QRadioButton::toggled, panel, update);
	for (int i = 0; i < values.size(); ++i)
		connect(values[i], &QDoubleSpinBox::valueChanged, panel,
			[this, values, spherical, updating, update, i]
			{
				if (*updating)
					return;
				*updating = true;
				if (i < 3)
				{
					std::array<double, 3> relative{ values[0]->value(), values[1]->value(), values[2]->value() };
					if (spherical->isChecked())
					{
						const double r = std::max(0., relative[0]);
						const double theta = relative[1] * std::numbers::pi / 180;
						const double phi = relative[2] * std::numbers::pi / 180;
						relative = { r * std::sin(theta) * std::cos(phi), r * std::sin(theta) * std::sin(phi), r * std::cos(theta) };
					}
					const auto focal = m_renderer->GetFocalPoint();
					m_renderer->SetCameraPosition(focal[0] + relative[0], focal[1] + relative[1], focal[2] + relative[2]);
				}
				else if (i < 6)
					m_renderer->SetFocalPoint(values[3]->value(), values[4]->value(), values[5]->value());
				else if (i == 6)
					m_renderer->SetParallelScale(values[6]->value());
				else if (i == 7)
					m_renderer->SetRoll(values[7]->value());
				else
					m_renderer->SetViewAngle(values[8]->value());
				m_renderer->GetRenderer()->ResetCameraClippingRange();
				*updating = false;
				update();
				Refresh();
			});
	auto animation = new QPushButton("Animation", panel);
	animation->setCheckable(true);
	animation->setToolTip("Repeat rotation steps when a rotation + or - button is pressed. Stop ends the motion.");
	animation->setObjectName("cameraAnimate");
	auto stop = new QPushButton("Stop", panel);
	stop->setObjectName("cameraStop");
	auto interval = new QSpinBox(panel);
	interval->setRange(1, 10000);
	interval->setValue(40);
	interval->setSuffix(" ms");
	interval->setToolTip("Time between camera rotation steps in milliseconds.");
	grid->addWidget(animation, 4, 0);
	grid->addWidget(stop, 4, 1);
	grid->addWidget(interval, 4, 2, 1, 2);
	connect(stop, &QPushButton::clicked, panel, [this]
		{
			m_renderer->StopAnimation();
		});
	connect(animation, &QPushButton::toggled, panel, [this](bool enabled)
		{
			if (!enabled)
				m_renderer->StopAnimation();
		});
	const QStringList rotations{ "Azimuth", "Elevation", "Yaw", "Pitch" };
	for (int i = 0; i < rotations.size(); ++i)
	{
		auto step = new PropertySpinBox(panel);
		step->setRange(0, 1e15);
		step->setDecimals(6);
		step->setSingleStep(.5);
		step->setValue(2);
		step->setSuffix(" deg");
		step->setKeyboardTracking(false);
		step->setMinimumWidth(65);
		step->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		step->setObjectName("cameraRotationStep_" + QString::number(i));
		step->setToolTip(i < 2 ? "Orbit the camera around the focal point by this angle (degrees)." : "Rotate the viewing direction around the camera position by this angle (degrees).");
		grid->addWidget(new QLabel(rotations[i], panel), 5 + i, 0);
		grid->addWidget(step, 5 + i, 1);
		for (int sign : { -1, 1 })
		{
			auto button = new QPushButton(sign < 0 ? "−" : "+", panel);
			button->setMinimumWidth(20);
			button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
			button->setObjectName("camera" + rotations[i] + (sign < 0 ? "Minus" : "Plus"));
			grid->addWidget(button, 5 + i, sign < 0 ? 2 : 3);
			connect(button, &QPushButton::clicked, panel, [this, animation, interval, step, sign, i, update]
				{
					const double delta = sign * step->value();
					m_renderer->StopAnimation();
					if (animation->isChecked())
					{
						const auto duration = static_cast<unsigned>(interval->value());
						switch (i)
						{
						case 0:
							m_renderer->AutoAzimuth(delta, duration);
							break;
						case 1:
							m_renderer->AutoElevation(delta, duration);
							break;
						case 2:
							m_renderer->AutoYaw(delta, duration);
							break;
						case 3:
							m_renderer->AutoPitch(delta, duration);
							break;
						}
					}
					else
					{
						switch (i)
						{
						case 0:
							m_renderer->Azimuth(delta);
							break;
						case 1:
							m_renderer->Elevation(delta);
							break;
						case 2:
							m_renderer->Yaw(delta);
							break;
						case 3:
							m_renderer->Pitch(delta);
							break;
						}
						update();
						Refresh();
					}
				});
		}
	}
	// ドラッグ・自動回転の変更通知をQtへまとめて渡す。静止中のポーリングは行わない。
	struct Observer
	{
		QWidget* panel;
		std::function<void()> update;
		bool pending = false;
	};
	auto observer = std::make_shared<Observer>(Observer{ panel, update });
	auto callback = vtkSmartPointer<vtkCallbackCommand>::New();
	callback->SetClientData(observer.get());
	callback->SetCallback([](vtkObject*, unsigned long, void* client_data, void*)
		{
			auto state = static_cast<Observer*>(client_data);
			if (state->pending)
				return;
			state->pending = true;
			QTimer::singleShot(0, state->panel, [state]
				{
					state->pending = false;
					state->update();
				});
		});
	vtkSmartPointer<vtkCamera> camera = m_renderer->GetRenderer()->GetActiveCamera();
	const auto tag = camera->AddObserver(vtkCommand::ModifiedEvent, callback);
	connect(panel, &QObject::destroyed, [camera, tag, observer]
		{
			camera->RemoveObserver(tag);
		});
	update();
	auto scroll = new QScrollArea(dock);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidget(panel);
	dock->setWidget(scroll);
	addDockWidget(Qt::BottomDockWidgetArea, dock);
}

void MainWindow::CameraProperties()
{
	auto dock = findChild<QDockWidget*>("cameraDock");
	dock->show();
	dock->raise();
}
} // namespace adapt::ive
