/*
	Description: opt-in AF_UNIX control socket for automated testing

	Copyright: See COPYING file that comes with this distribution

*/
#ifndef CTRLSOCK_H
#define CTRLSOCK_H

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>

class QSocketNotifier;

class CtrlSocket : public QObject {
Q_OBJECT
public:
	using Handler = std::function<QByteArray(const QString& cmd,
	                                         const QString& arg,
	                                         bool& keepDisabled)>;

	explicit CtrlSocket(QObject* parent = NULL);
	~CtrlSocket() override;

	bool start(const QByteArray& sockPath);
	void setHandler(Handler fn) { handler = std::move(fn); }
	void setEnabled(bool on);
	static QString jsonEscape(const QString& s);

private slots:
	void onActivated();

private:
	void cleanup();
	static void sendReply(int fd, const QByteArray& msg);

	int listenFd;
	QByteArray boundPath;
	QPointer<QSocketNotifier> notifier;
	Handler handler;
};

#endif // CTRLSOCK_H
