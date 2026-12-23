#ifndef ADAPT_IVE_CORE_VIDEORECORDER_H
#define ADAPT_IVE_CORE_VIDEORECORDER_H

#include <QImage>
#include <QProcess>
#include <QTemporaryFile>
#include <QElapsedTimer>

namespace adapt::ive
{
// Qtの画面取得とFFmpegのエンコードを標準入出力で接続する。OS固有の録画APIは使わない。
class VideoRecorder
{
public:
	static QString Program();
	static QStringList Encoders(const QString& program);
	VideoRecorder(const QString& path, QSize size, int fps, const QString& encoder,
		int crf, const QString& preset, const QString& program, bool realtime = false);
	~VideoRecorder();
	bool AddFrame(const QImage& frame);
	void Finish();

private:
	void ReadErrors();
	QProcess m_process;
	QTemporaryFile m_temporary;
	QString m_path;
	QSize m_size;
	QByteArray m_errors;
	bool m_finished = false;
	bool m_has_frames = false;
	bool m_realtime;
	int m_fps;
	qint64 m_written = 0;
	QElapsedTimer m_clock;
	QByteArray m_last_frame;
};
} // namespace adapt::ive

#endif
