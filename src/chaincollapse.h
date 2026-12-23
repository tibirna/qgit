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
class ShaString;

struct ChainSpan {
	enum MergeKind {
		NotMerge = 0,
		SimpleMerge,  // 2-parent, side chain returns to M->parent(0) -> [⊃ +N]
		CrossMerge,   // 2-parent, side chain forked earlier          -> [⊃x +N]
		OctopusMerge  // 3+ parents, last side chain folded onto M    -> [⊃3 +N]
	};
	ChainSpan() : startRow(-1), endRow(-1) {}
	ChainSpan(int s, int e) : startRow(s), endRow(e) {}
	int startRow;
	int endRow;
	bool isMergeBubble = false;
	MergeKind mergeKind = NotMerge;
	int parentCount = 0;
	int count() const { return endRow - startRow + 1; }
	int hiddenCount() const { return isMergeBubble ? (endRow - startRow) : count(); }
};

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
	QString snapshotPath;   // --snapshot=<file.png> (grab window and quit)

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
bool isRefHidden(const QString& refName, uint refType, const RefViewOpts& opts,
                 bool isCurrentBranch = false);
bool hasVisibleRef(const ShaString& sha, const Git* git, const RefViewOpts& opts);
QStringList filterHiddenRefs(const QStringList& refs, uint refType, const RefViewOpts& opts,
                             const QString& currentBranch = QString());

// A visible row node used to compute compact graph lanes over collapsed rows.
struct CompactLaneNode {
	QString sha;
	QStringList parents;
	bool isBoundary = false;
	bool isApplied = false;
};

// Recompute Lanes over a list of visible nodes without mutating FileHistory.
QVector<QVector<int>> computeCompactLanes(const QVector<CompactLaneNode>& nodes);

// Find maximal contiguous runs of commits with 1 parent, 1 child, and no
// visible (non-hidden) refs. Only runs of length >= minLen are returned.
QVector<ChainSpan> computeChains(const FileHistory* fh, const Git* git, int minLen = 2,
                                 const RefViewOpts& opts = RefViewOpts());

#endif // CHAINCOLLAPSE_H
