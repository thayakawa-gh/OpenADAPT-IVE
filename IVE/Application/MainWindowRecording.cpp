#include <IVE/Application/MainWindow.h>
#include <IVE/Application/VideoRecorder.h>
#include <IVE/Widgets/FileDialogs.h>
#include <QVTKOpenGLNativeWidget.h>
#include <QDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>

namespace adapt::ive
{
QImage MainWindow::CaptureView() const
{
	// GUIからのPNG保存とMCPへの画像返却には同じ描画領域を使う。他のウィンドウは含めない。
	return m_view->grabFramebuffer();
}

void MainWindow::Recording()
{
	try
	{
		if (m_recording)
		{
			m_record_timer->stop();
			m_recording = false;
			m_recorder->Finish();
			m_recorder.reset();
			statusBar()->showMessage("Recording saved.");
			return;
		}
		const auto program = VideoRecorder::Program();
		const auto available = VideoRecorder::Encoders(program);
		if (available.isEmpty())
			throw std::runtime_error("FFmpeg has no supported H.264, HEVC, VP9 or AV1 encoder.");
		QDialog dialog(this);
		dialog.setWindowTitle("Recording");
		QFormLayout form(&dialog);
		QComboBox encoder(&dialog), speed(&dialog);
		const QMap<QString, QString> labels{ { "libx264", "H.264 (MP4)" }, { "libx265", "HEVC / H.265 (MP4)" },
			{ "libvpx-vp9", "VP9 (WebM)" }, { "libaom-av1", "AV1 (WebM)" } };
		for (const auto& name : available)
			encoder.addItem(labels.value(name, name), name);
		encoder.setCurrentIndex(std::max(0, encoder.findData(QSettings().value("Recording/encoder", "libx264"))));
		speed.addItems({ "ultrafast", "superfast", "veryfast", "faster", "fast", "medium", "slow" });
		speed.setCurrentText(QSettings().value("Recording/preset", "veryfast").toString());
		QSpinBox frame_rate(&dialog), quality(&dialog);
		frame_rate.setRange(1, 120);
		frame_rate.setValue(QSettings().value("Recording/fps", 25).toInt());
		quality.setRange(0, 51);
		quality.setValue(QSettings().value("Recording/crf", 23).toInt());
		form.addRow("Codec", &encoder);
		form.addRow("Frames per second", &frame_rate);
		form.addRow("CRF (lower = higher quality)", &quality);
		form.addRow("H.264 / HEVC speed", &speed);
		QLabel backend("FFmpeg: " + program, &dialog);
		backend.setTextInteractionFlags(Qt::TextSelectableByMouse);
		backend.setWordWrap(true);
		form.addRow(&backend);
		QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
		form.addRow(&buttons);
		connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
		connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		if (dialog.exec() != QDialog::Accepted)
			return;
		const auto codec = encoder.currentData().toString();
		const bool mp4 = codec == "libx264" || codec == "libx265";
		const auto path = SaveFileDialog(this, "Record video", mp4 ? "capture.mp4" : "capture.webm",
			mp4 ? "MP4 (*.mp4)" : "WebM (*.webm)");
		if (path.isEmpty())
			return;
		const int fps = frame_rate.value();
		m_recorder = std::make_unique<VideoRecorder>(path, m_view->grabFramebuffer().size(), fps, codec,
			quality.value(), speed.currentText(), program, true);
		m_recorder->AddFrame(m_view->grabFramebuffer());
		QSettings settings;
		settings.setValue("Recording/encoder", codec);
		settings.setValue("Recording/fps", fps);
		settings.setValue("Recording/crf", quality.value());
		settings.setValue("Recording/preset", speed.currentText());
		if (!m_record_timer)
		{
			m_record_timer = new QTimer(this);
			connect(m_record_timer, &QTimer::timeout, this,
				[this]
				{
					try
					{
						if (!m_recorder->AddFrame(m_view->grabFramebuffer()))
							throw std::runtime_error("Video encoding cannot keep up. Recording stopped; reduce FPS or use a faster preset.");
					}
					catch (const std::exception& e)
					{
						const std::string message = e.what();
						m_record_timer->stop();
						m_recording = false;
						UpdateActionIcons();
						try
						{
							m_recorder->Finish();
						}
						catch (const std::exception&)
						{
						}
						m_recorder.reset();
						ShowError(message.c_str());
					}
				});
		}
		m_recording = true;
		m_record_timer->start(1000 / fps);
		statusBar()->showMessage("Recording… Use Start / stop recording to save.");
	}
	catch (const std::exception& e)
	{
		ShowError(e.what());
	}
}
} // namespace adapt::ive
