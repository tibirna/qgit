/*
	Description: opt-in AF_UNIX control socket for automated testing

	Copyright: See COPYING file that comes with this distribution

*/
#include "ctrlsock.h"

#ifndef Q_OS_WIN32
#include <QSocketNotifier>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#endif

CtrlSocket::CtrlSocket(QObject* parent) : QObject(parent), listenFd(-1) {}

CtrlSocket::~CtrlSocket() {
	cleanup();
}

void CtrlSocket::cleanup() {
#ifndef Q_OS_WIN32
	if (notifier) {
		notifier->setEnabled(false);
		delete notifier.data();
		notifier.clear();
	}
	if (listenFd >= 0) {
		::close(listenFd);
		listenFd = -1;
	}
	if (!boundPath.isEmpty()) {
		struct stat lst;
		if (::lstat(boundPath.constData(), &lst) == 0 && S_ISSOCK(lst.st_mode))
			::unlink(boundPath.constData());
		boundPath.clear();
	}
#endif
}

void CtrlSocket::setEnabled(bool on) {
#ifndef Q_OS_WIN32
	if (notifier)
		notifier->setEnabled(on);
#else
	Q_UNUSED(on);
#endif
}

bool CtrlSocket::start(const QByteArray& sockPath) {
#ifndef Q_OS_WIN32
	if (sockPath.isEmpty() || listenFd >= 0)
		return false;
	if (sockPath.size() >= static_cast<int>(sizeof(sockaddr_un::sun_path))) {
		fprintf(stderr, "qgit: warning: QGIT_CTRL_SOCK path too long (%d bytes)\n",
		        sockPath.size());
		fflush(stderr);
		return false;
	}
	struct stat lst;
	if (::lstat(sockPath.constData(), &lst) == 0) {
		if (!S_ISSOCK(lst.st_mode)) {
			fprintf(stderr, "qgit: warning: QGIT_CTRL_SOCK '%s' exists and is not a socket\n",
			        sockPath.constData());
			fflush(stderr);
			return false;
		}
		::unlink(sockPath.constData());
	}
	int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return false;

	int fl = ::fcntl(fd, F_GETFL, 0);
	int fdfl = ::fcntl(fd, F_GETFD, 0);
	bool fOk = (fl >= 0 && ::fcntl(fd, F_SETFL, fl | O_NONBLOCK) >= 0 &&
	            fdfl >= 0 && ::fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC) >= 0);

	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	memcpy(addr.sun_path, sockPath.constData(), static_cast<size_t>(sockPath.size()));

	if (!fOk ||
	    ::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 ||
	    ::chmod(sockPath.constData(), 0600) != 0 ||
	    ::listen(fd, 4) != 0) {
		fprintf(stderr, "qgit: warning: failed to setup control socket %s: %s\n",
		        sockPath.constData(), strerror(errno));
		fflush(stderr);
		::close(fd);
		return false;
	}
	listenFd = fd;
	boundPath = sockPath;
	notifier = new QSocketNotifier(listenFd, QSocketNotifier::Read, this);
	notifier->setObjectName("ctrlSockNotifier");
	connect(notifier, &QSocketNotifier::activated, this, &CtrlSocket::onActivated);
	fprintf(stderr, "qgit: control socket listening on %s\n", sockPath.constData());
	fflush(stderr);
	return true;
#else
	Q_UNUSED(sockPath);
	return false;
#endif
}

QString CtrlSocket::jsonEscape(const QString& s) {
	QString out;
	out.reserve(s.size() + 8);
	for (QChar ch : s) {
		ushort u = ch.unicode();
		if (u == '\\')
			out += "\\\\";
		else if (u == '"')
			out += "\\\"";
		else if (u == '\n')
			out += "\\n";
		else if (u == '\r')
			out += "\\r";
		else if (u == '\t')
			out += "\\t";
		else if (u < 0x20)
			out += QString("\\u%1").arg(u, 4, 16, QLatin1Char('0'));
		else
			out += ch;
	}
	return out;
}

void CtrlSocket::sendReply(int fd, const QByteArray& msg) {
#ifndef Q_OS_WIN32
	QByteArray out = msg;
	if (!out.endsWith('\n'))
		out.append('\n');
	const char* p = out.constData();
	size_t left = static_cast<size_t>(out.size());
	while (left > 0) {
#ifdef MSG_NOSIGNAL
		ssize_t w = ::send(fd, p, left, MSG_NOSIGNAL);
#else
		ssize_t w = ::send(fd, p, left, 0);
#endif
		if (w < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		p += w;
		left -= static_cast<size_t>(w);
	}
#else
	Q_UNUSED(fd);
	Q_UNUSED(msg);
#endif
}

void CtrlSocket::onActivated() {
#ifndef Q_OS_WIN32
	if (!notifier || !notifier->isEnabled())
		return;
	struct NotifierGuard {
		QPointer<QSocketNotifier> n;
		bool restore;
		explicit NotifierGuard(QPointer<QSocketNotifier> p) : n(p), restore(p && p->isEnabled()) {
			if (n)
				n->setEnabled(false);
		}
		~NotifierGuard() {
			if (restore && n)
				n->setEnabled(true);
		}
	} guard(notifier);

	const int maxReqBytes = 4096;
	const int maxAccepts = 8;
	for (int ai = 0; ai < maxAccepts && listenFd >= 0; ++ai) {
		int cfd = ::accept(listenFd, NULL, NULL);
		if (cfd < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		int fl = ::fcntl(cfd, F_GETFL, 0);
		if (fl >= 0)
			::fcntl(cfd, F_SETFL, fl & ~O_NONBLOCK);
		int fdfl = ::fcntl(cfd, F_GETFD, 0);
		if (fdfl >= 0)
			::fcntl(cfd, F_SETFD, fdfl | FD_CLOEXEC);

		struct timeval tv;
		tv.tv_sec = 0;
		tv.tv_usec = 200000;
		::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

		QByteArray req;
		char buf[1024];
		bool tooLong = false;
		bool gotNl = false;
		for (;;) {
			ssize_t n = ::read(cfd, buf, sizeof(buf));
			if (n < 0) {
				if (errno == EINTR)
					continue;
				break;
			}
			if (n == 0)
				break;
			req.append(buf, static_cast<int>(n));
			if (req.contains('\n')) {
				gotNl = true;
				break;
			}
			if (req.size() > maxReqBytes) {
				tooLong = true;
				break;
			}
		}
		if (tooLong) {
			sendReply(cfd, "err request-too-long");
			::close(cfd);
			continue;
		}
		if (!gotNl) {
			sendReply(cfd, "err unterminated-request");
			::close(cfd);
			continue;
		}
		req.truncate(req.indexOf('\n'));
		QString line = QString::fromUtf8(req).trimmed();
		int sp = line.indexOf(' ');
		QString cmd = (sp >= 0) ? line.left(sp) : line;
		QString arg = (sp >= 0) ? line.mid(sp + 1).trimmed() : QString();

		bool keepDisabled = false;
		QByteArray resp = handler ? handler(cmd, arg, keepDisabled) : QByteArray("err no-handler");
		if (keepDisabled)
			guard.restore = false;
		sendReply(cfd, resp);
		::close(cfd);
		if (keepDisabled)
			return;
	}
#endif
}
