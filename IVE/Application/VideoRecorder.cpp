#include <IVE/Application/VideoRecorder.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <cstring>
#include <stdexcept>

namespace adapt::ive
{
QString VideoRecorder::Program()
{
	const auto override = qEnvironmentVariable("IVE_FFMPEG");
	if (!override.isEmpty())
		return override;
	const auto configured = QSettings().value("Recording/ffmpeg", "ffmpeg").toString();
	if (configured != "ffmpeg")
		return configured;
	const auto bundled = QStandardPaths::findExecutable("ffmpeg", { QCoreApplication::applicationDirPath() });
	return bundled.isEmpty() ? configured : bundled;
}

QStringList VideoRecorder::Encoders(const QString& program)
{
	QProcess process;
	process.start(program, { "-hide_banner", "-encoders" });
	if (!process.waitForStarted(5000))
		throw std::runtime_error("FFmpeg was not found. Set Recording/ffmpeg in application settings.");
	if (!process.waitForFinished(10000) || process.exitCode() != 0)
		throw std::runtime_error("Cannot query FFmpeg video encoders.");
	QStringList result;
	const auto output = QString::fromUtf8(process.readAllStandardOutput());
	for (const auto* name : { "libx264", "libx265", "libvpx-vp9", "libaom-av1" })
		if (output.contains(QRegularExpression("\\b" + QString(name) + "\\s")))
			result.append(QString(name));
	return result;
}

VideoRecorder::VideoRecorder(const QString& path, QSize size, int fps, const QString& encoder,
	int crf, const QString& preset, const QString& program, bool realtime)
	: m_temporary(QFileInfo(path).absolutePath() + "/.ive-recording-XXXXXX." + QFileInfo(path).suffix()),
	  m_path(path), m_size(size), m_realtime(realtime), m_fps(fps)
{
	if (size.width() < 1 || size.height() < 1 || fps < 1 || fps > 120 || crf < 0 || crf > 51)
		throw std::runtime_error("Invalid recording dimensions, frame rate or quality.");
	if (!QStringList{ "libx264", "libx265", "libvpx-vp9", "libaom-av1" }.contains(encoder))
		throw std::runtime_error("Unsupported recording encoder.");
	if (!m_temporary.open())
		throw std::runtime_error(m_temporary.errorString().toStdString());
	m_temporary.close();
	QStringList arguments{ "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
		"-f", "rawvideo", "-pixel_format", "rgb24", "-video_size",
		QString("%1x%2").arg(size.width()).arg(size.height()), "-framerate", QString::number(fps),
		"-i", "pipe:0", "-an", "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-c:v", encoder,
		"-crf", QString::number(crf), "-pix_fmt", "yuv420p" };
	if (encoder == "libx264" || encoder == "libx265")
		arguments << "-preset" << preset << "-movflags" << "+faststart";
	else
		arguments << "-b:v" << "0" << "-cpu-used" << "6";
	arguments << m_temporary.fileName();
	m_process.setStandardOutputFile(QProcess::nullDevice());
	QObject::connect(&m_process, &QProcess::readyReadStandardError, &m_process, [this]
		{
			ReadErrors();
		});
	m_process.start(program, arguments);
	if (!m_process.waitForStarted(5000))
		throw std::runtime_error(m_process.errorString().toStdString());
}

VideoRecorder::~VideoRecorder()
{
	if (m_process.state() != QProcess::NotRunning)
	{
		m_process.kill();
		m_process.waitForFinished(3000);
	}
}

void VideoRecorder::ReadErrors()
{
	m_errors += m_process.readAllStandardError();
	m_errors = m_errors.right(65536);
}

bool VideoRecorder::AddFrame(const QImage& frame)
{
	ReadErrors();
	if (m_finished || m_process.state() != QProcess::Running)
		throw std::runtime_error("Video encoder stopped: " + m_errors.toStdString());
	const qint64 bytes_per_frame = qint64(m_size.width()) * m_size.height() * 3;
	if (!m_clock.isValid())
		m_clock.start();
	const auto target = m_realtime ? m_clock.elapsed() * m_fps / 1000 + 1 : m_written + 1;
	const auto needed = target - m_written;
	if (needed <= 0)
		return true;
	// エンコーダが遅い場合でもGUIを待たせず、生フレームを無制限に蓄積しない。
	if (needed > 3 || m_process.bytesToWrite() + needed * bytes_per_frame > bytes_per_frame * 3)
		return false;
	auto image = frame.size() == m_size ? frame : frame.scaled(m_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	if (image.size() != m_size)
	{
		QImage canvas(m_size, QImage::Format_RGB888);
		canvas.fill(Qt::black);
		// サイズ変更時は中央へ配置し、録画途中で画角を歪めない。
		image = image.convertToFormat(QImage::Format_RGB888);
		for (int y = 0; y < image.height(); ++y)
			std::memcpy(canvas.scanLine(y + (m_size.height() - image.height()) / 2) +
					(m_size.width() - image.width()) / 2 * 3,
				image.constScanLine(y), size_t(image.width()) * 3);
		image = std::move(canvas);
	}
	image = image.convertToFormat(QImage::Format_RGB888);
	QByteArray packed(bytes_per_frame, Qt::Uninitialized);
	for (int y = 0; y < m_size.height(); ++y)
		std::memcpy(packed.data() + qint64(y) * m_size.width() * 3, image.constScanLine(y), size_t(m_size.width()) * 3);
	// タイマーの小さな遅延では直前のフレームを補い、動画の再生時間を縮めない。
	for (qint64 i = 0; i < needed; ++i)
	{
		const auto& bytes = i + 1 < needed && !m_last_frame.isEmpty() ? m_last_frame : packed;
		if (m_process.write(bytes) != bytes.size())
			throw std::runtime_error("Cannot send a frame to FFmpeg.");
		++m_written;
	}
	m_last_frame = std::move(packed);
	m_has_frames = true;
	return true;
}

void VideoRecorder::Finish()
{
	if (m_finished)
		return;
	m_process.closeWriteChannel();
	if (!m_process.waitForFinished(30000) && m_process.state() != QProcess::NotRunning)
		throw std::runtime_error("Timed out while finishing video encoding.");
	ReadErrors();
	if (!m_has_frames || m_process.exitStatus() != QProcess::NormalExit || m_process.exitCode() != 0)
		throw std::runtime_error("Video encoding failed: " + m_errors.toStdString());
	QFile input(m_temporary.fileName());
	QSaveFile output(m_path);
	if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
		throw std::runtime_error("Cannot save encoded video.");
	// 成功した動画だけを確定する。エンコーダ失敗で既存ファイルを破壊しない。
	while (!input.atEnd())
	{
		const auto bytes = input.read(1024 * 1024);
		if (bytes.isEmpty() || output.write(bytes) != bytes.size())
			throw std::runtime_error("Failed to copy encoded video.");
	}
	if (!output.commit())
		throw std::runtime_error(output.errorString().toStdString());
	m_finished = true;
}
} // namespace adapt::ive
