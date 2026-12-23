#include <QStandardPaths>
#include <IVE/Application/VideoRecorder.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
#include <stdexcept>

using namespace adapt::ive;
void Check(bool value, const char* message)
{
	if (!value)
		throw std::runtime_error(message);
}
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QStandardPaths::setTestModeEnabled(true);
	try
	{
		Check(argc == 2, "FFmpeg executable argument required");
		const QString program = QString::fromLocal8Bit(argv[1]);
		Check(VideoRecorder::Encoders(program).contains("libx264"), "H.264 encoder available");
		QTemporaryDir directory;
		const auto path = directory.filePath("test.mp4");
		{
			VideoRecorder recorder(path, QSize(17, 17), 25, "libx264", 18, "veryfast", program);
			QImage frame(17, 17, QImage::Format_RGB888);
			frame.fill(Qt::red);
			Check(recorder.AddFrame(frame), "Red frame accepted");
			frame.fill(Qt::blue);
			Check(recorder.AddFrame(frame), "Blue frame accepted");
			recorder.Finish();
			recorder.Finish();
		}
		QFile file(path);
		Check(file.open(QIODevice::ReadOnly), "MP4 exists");
		const auto original = file.readAll();
		Check(original.contains("ftyp") && original.contains("avc1"), "MP4 contains H.264");
		file.close();
		QProcess decoder;
		decoder.start(program, { "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1" });
		Check(decoder.waitForFinished(10000) && decoder.exitCode() == 0, "Decode recorded MP4");
		const auto decoded = decoder.readAllStandardOutput();
		const int frame_bytes = 18 * 18 * 3;
		Check(decoded.size() == frame_bytes * 2, "Frame count and even padding");
		Check(static_cast<unsigned char>(decoded[0]) > 220 && static_cast<unsigned char>(decoded[2]) < 30, "Red frame decodes");
		Check(static_cast<unsigned char>(decoded[frame_bytes + 2]) > 220, "Blue frame decodes");
		bool rejected = false;
		try
		{
			VideoRecorder recorder(path, QSize(16, 16), 25, "libx264", 18, "invalid-preset", program);
			QImage frame(16, 16, QImage::Format_RGB32);
			frame.fill(Qt::red);
			recorder.AddFrame(frame);
			recorder.Finish();
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		Check(rejected, "Encoder failure reported");
		Check(file.open(QIODevice::ReadOnly) && file.readAll() == original, "Failed recording preserves existing file");
		std::cout << "H.264 recording and decoding passed\n";
		return 0;
	}
	catch (const std::exception& e)
	{
		std::cerr << e.what() << '\n';
		return 1;
	}
}
