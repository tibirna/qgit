/*
        Description: detect collapsible linear commit chains in FileHistory

        Copyright: See COPYING file that comes with this distribution
*/

#ifndef CHAINCOLLAPSE_H
#define CHAINCOLLAPSE_H

#include <QString>
#include <QStringList>
#include <QVector>

class FileHistory;
class Git;

// View options controlling ref visibility and linear chain collapsing.
// Shared across QSettings, QGIT_OPTS env var, CLI args, and the UI popup.
struct RefViewOpts {
	bool hideRemotes = false;
	bool hideTags = false;
	bool hideBranches = false;
	bool collapseChains = false;
	QStringList hideGlobs;  // --hide=<glob>
	QStringList allowGlobs; // --allow=<glob> (overrides hides; no bash '!' needed)
	QString firstCommit;    // --1st=<commit> (forwards ^<commit> to git log)
	bool firstOlder = false;// -o (with --1st, step back by ~1)

	void loadSettings();
	void saveSettings() const;
	// Parse recognized flags from args into *this; unknown args go to remaining.
	void parseArgs(const QStringList& args, QStringList* remaining = nullptr);
	QString toArgsString() const;
	void printEnvToStderr() const;

	// Effective startup options: QSettings < QGIT_OPTS < CLI argv.
	static RefViewOpts loadEffective(const QStringList& cliArgs);
};

// Wildcard glob matching (e.g. "archive/*", "wip/*").
bool isRefHidden(const QString& refName, const QStringList& patterns);
bool isRefHidden(const QString& refName, uint refType, const RefViewOpts& opts,
                 bool isCurrentBranch = false);
QStringList filterHiddenRefs(const QStringList& refs, const QStringList& patterns);
QStringList filterHiddenRefs(const QStringList& refs, uint refType, const RefViewOpts& opts,
                             const QString& currentBranch = QString());

#endif // CHAINCOLLAPSE_H
