/*
	Author: Marco Costalba (C) 2005-2007
	Author: Sebastian Pipping (C) 2021

	Copyright: See COPYING file that comes with this distribution

*/

#include <QApplication>
#include <QSettings>
#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
	#include <QCommandLineParser>
	#include <QElapsedTimer>
	#include <QHash>
	#include <QMetaEnum>
	#include <QThread>
	#include <QTimerEvent>
	#include <QVector>
	#include <algorithm>
	#include <cstdio>
#else
	#include <QCoreApplication>
	#include <QStringList>
	#include <iostream>
#endif
#include "config.h" // defines PACKAGE_VERSION
#include "common.h"
#include "mainimpl.h"

#if defined(_MSC_VER) && defined(NDEBUG)
	#pragma comment(linker,"/entry:mainCRTStartup")
	#pragma comment(linker,"/subsystem:windows")
#endif

using namespace QGit;

#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
class QGitApp : public QApplication {
public:
	QGitApp(int& argc, char** argv)
	    : QApplication(argc, argv), slowMs(0), summaryMs(10000), totalSlow(0) {
		QByteArray env = qgetenv("QGIT_SLOW_EVENT_MS");
		if (!env.isEmpty()) {
			bool ok = false;
			qint64 val = env.toLongLong(&ok);
			if (ok && val > 0)
				slowMs = val;
		}
		QByteArray senv = qgetenv("QGIT_SLOW_SUMMARY_MS");
		if (!senv.isEmpty()) {
			bool ok = false;
			qint64 val = senv.toLongLong(&ok);
			if (ok && val >= 0)
				summaryMs = val;
		}
		if (slowMs > 0)
			summaryTimer.start();
	}

	~QGitApp() override {
		if (slowMs > 0 && !buckets.isEmpty())
			printSummary("exit");
	}

	bool notify(QObject* receiver, QEvent* event) override {
		if (slowMs <= 0 || QThread::currentThread() != thread())
			return QApplication::notify(receiver, event);

		// Capture metadata before dispatch: receivers (e.g. single-shot
		// timers) may destroy themselves inside notify().
		int evType = event ? static_cast<int>(event->type()) : -1;
		int timerId = (event && event->type() == QEvent::Timer)
		              ? static_cast<QTimerEvent*>(event)->timerId()
		              : -1;
		const char* cls = (receiver && receiver->metaObject())
		                  ? receiver->metaObject()->className()
		                  : "<null>";
		QByteArray name = receiver ? receiver->objectName().toLocal8Bit() : QByteArray();

		struct FrameGuard {
			QVector<qint64>& stack;
			QElapsedTimer timer;
			qint64 wallNs;
			qint64 childNs;
			bool popped;
			explicit FrameGuard(QVector<qint64>& s) : stack(s), wallNs(0), childNs(0), popped(false) {
				stack.append(0);
				timer.start();
			}
			void pop() {
				if (popped)
					return;
				popped = true;
				wallNs = timer.nsecsElapsed();
				childNs = stack.takeLast();
				if (!stack.isEmpty())
					stack.last() += wallNs;
			}
			~FrameGuard() { pop(); }
		};

		FrameGuard frame(nestedStack);
		bool ret = QApplication::notify(receiver, event);
		frame.pop();

		qint64 selfMs = (frame.wallNs - frame.childNs) / 1000000;
		if (selfMs >= slowMs) {
			const char* evName = nullptr;
			switch (evType) {
			case ERROR_EV:      evName = "ERROR_EV"; break;
			case POPUP_LIST_EV: evName = "POPUP_LIST_EV"; break;
			case POPUP_FILE_EV: evName = "POPUP_FILE_EV"; break;
			case POPUP_TREE_EV: evName = "POPUP_TREE_EV"; break;
			case MSG_EV:        evName = "MSG_EV"; break;
			case ANN_PRG_EV:    evName = "ANN_PRG_EV"; break;
			case UPD_DM_EV:     evName = "UPD_DM_EV"; break;
			case UPD_DM_MST_EV: evName = "UPD_DM_MST_EV"; break;
			default: break;
			}
#if QT_VERSION >= QT_VERSION_CHECK(5, 5, 0)
			if (!evName) {
				static const QMetaEnum evEnum = QMetaEnum::fromType<QEvent::Type>();
				evName = evEnum.valueToKey(evType);
			}
#endif
			QByteArray evLabel = evName ? QByteArray(evName) : QByteArray::number(evType);
			QByteArray key = evLabel + " " + cls;
			if (!name.isEmpty())
				key += "/" + name;

			Bucket& b = buckets[key];
			++b.count;
			b.totalMs += selfMs;
			if (selfMs > b.maxMs)
				b.maxMs = selfMs;
			++totalSlow;

			if (timerId >= 0) {
				fprintf(stderr, "qgit: slow %lld ms [%s id=%d] %s\n",
				        static_cast<long long>(selfMs),
				        evLabel.constData(),
				        timerId,
				        (key.mid(evLabel.size() + 1)).constData());
			} else {
				fprintf(stderr, "qgit: slow %lld ms [%s] %s\n",
				        static_cast<long long>(selfMs),
				        evLabel.constData(),
				        (key.mid(evLabel.size() + 1)).constData());
			}
			fflush(stderr);
		}
		if (summaryMs > 0 && !buckets.isEmpty() && summaryTimer.elapsed() >= summaryMs) {
			printSummary("window");
			summaryTimer.restart();
		}
		return ret;
	}

private:
	struct Bucket {
		int count = 0;
		qint64 totalMs = 0;
		qint64 maxMs = 0;
	};

	void printSummary(const char* tag) {
		struct Entry {
			QByteArray key;
			Bucket b;
		};
		QVector<Entry> sorted;
		sorted.reserve(buckets.size());
		for (auto it = buckets.constBegin(); it != buckets.constEnd(); ++it)
			sorted.append({it.key(), it.value()});
		std::sort(sorted.begin(), sorted.end(), [](const Entry& a, const Entry& b) {
			return a.b.totalMs > b.b.totalMs;
		});

		fprintf(stderr, "qgit: --- slow-event summary (%s, >=%lld ms, %d events) ---\n",
		        tag, static_cast<long long>(slowMs), totalSlow);
		int limit = qMin(sorted.size(), 8);
		for (int i = 0; i < limit; ++i) {
			const Entry& e = sorted[i];
			fprintf(stderr, "qgit:   %6lld ms total | %5lld ms max | %3d hits | %s\n",
			        static_cast<long long>(e.b.totalMs),
			        static_cast<long long>(e.b.maxMs),
			        e.b.count,
			        e.key.constData());
		}
		fflush(stderr);
		buckets.clear();
		totalSlow = 0;
	}

	qint64 slowMs;
	qint64 summaryMs;
	int totalSlow;
	QVector<qint64> nestedStack;
	QHash<QByteArray, Bucket> buckets;
	QElapsedTimer summaryTimer;
};
#endif

int main(int argc, char* argv[]) {

#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
	QGitApp app(argc, argv);
#else
	QApplication app(argc, argv);
#endif
#if QT_VERSION_CHECK(5, 6, 0) <= QT_VERSION && QT_VERSION < QT_VERSION_CHECK(6,0,0)
	app.setAttribute(Qt::AA_UseHighDpiPixmaps, true);
#endif
	QCoreApplication::setOrganizationName(ORG_KEY);
	QCoreApplication::setApplicationName(APP_KEY);

#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
	QCommandLineParser parser;
	QCoreApplication::setApplicationVersion(PACKAGE_VERSION);
	parser.addHelpOption();
	parser.addVersionOption();
	parser.setApplicationDescription(
		"QGit, a Git GUI viewer"
#ifdef QGIT_ENABLE_SNAPSHOT
		"\n\nSnapshot / recording options (POSIX, opt-in build):\n"
		"  --snap[=]<spec>                   Output spec (~ expanded): dir/, prefix, or file.png\n"
		"                                    (omitted/\"\" -> /tmp/qgit-<pid>; *.png auto-captures on load;\n"
		"                                    SIGUSR1=png or stop rec, SIGUSR2=rec toggle to <base>-rec-*)\n"
		"  --snap-fps[=]<N>                  Recording frame rate for SIGUSR2 (1..30, default 2)\n"
		"  --snap-audio / --no-snap-audio    Record mic via pw-record during SIGUSR2 capture\n"
		"  --snap-mux / --no-snap-mux        Auto-mux frames (+ audio) into .mp4 via ffmpeg"
#endif
	);
	parser.addPositionalArgument("git-log-args",
		"Arguments forwarded to \"git log\"; for example:\n"
		"   qgit --no-merges\n"
		"   qgit v2.6.18.. include/scsi \\\n"
		"                  drivers/scsi\n"
		"   qgit --since=\"2 weeks ago\" -- kernel/\n"
		"   qgit -r --name-status release..test\n"
		"See \"man git-log\" for details.",
		"[git-log-args]");

	parser.parse(app.arguments());

	if (parser.isSet("help")
			|| parser.isSet("help-all")
			|| parser.isSet("version")) {
		QCoreApplication::setApplicationName("QGit");
		parser.process(app.arguments());  // exits the process
	}
#else
	QStringList arguments = QCoreApplication::arguments();
	bool showHelp = false;
	bool showVersion = false;
	QStringList gitLogArgs;

	for (int i = 1; i < arguments.size(); ++i) {
		QString arg = arguments.at(i);
		if (arg == "--help" || arg == "-h") {
			showHelp = true;
		} else if (arg == "--version" || arg == "-v") {
			showVersion = true;
		} else {
			gitLogArgs.append(arg); // Collect positional arguments
		}
	}

	if (showHelp) {
		std::cout << "Usage: qgit [options] [git-log-args]\n"
			<< "Options:\n"
			<< "  --help, -h          Show this help message\n"
			<< "  --version, -v       Show application version\n"
			<< "\n"
			<< "Arguments:\n"
			<< "  git-log-args        Arguments forwarded to \"git log\"\n"
			<< "                      See \"man git-log\" for details.\n";
		return 0; // Exit after showing help
	}

	if (showVersion) {
		std::cout << "QGit version: " << PACKAGE_VERSION << "\n";
		return 0; // Exit after showing version
	}

	// Process git-log-args as needed
	foreach (const QString& arg, gitLogArgs) {
		std::cout << "Git log argument: " << arg.toStdString() << "\n";
	}
#endif

	/* On Windows msysgit exec directory is set up
	 * during installation so to always find git.exe
	 * also if not in PATH
	 */
	QSettings set;
	GIT_DIR = set.value(GIT_DIR_KEY).toString();

	initMimePix();

	MainImpl* mainWin = new MainImpl;
	mainWin->show();
	QObject::connect(&app, SIGNAL(lastWindowClosed()), &app, SLOT(quit()));
	bool ret = app.exec();

	freeMimePix();
	return ret;
}
