/*
        Description: detect collapsible linear commit chains in FileHistory

        Copyright: See COPYING file that comes with this distribution
*/

#include "chaincollapse.h"
#include "FileHistory.h"
#include "common.h"
#include "git.h"
#include "lanes.h"
#include <QSettings>
#include <cstdio>
#if QT_VERSION >= 0x060000
#include <QRegularExpression>
#else
#include <QRegExp>
#endif

static bool globMatches(const QString& name, const QString& pat) {

#if QT_VERSION >= 0x060000
	QRegularExpression re = QRegularExpression::fromWildcard(
		pat, Qt::CaseSensitive, QRegularExpression::DefaultWildcardConversion);
	return re.match(name).hasMatch();
#else
	QRegExp re(pat, Qt::CaseSensitive, QRegExp::Wildcard);
	return re.exactMatch(name);
#endif
}

static QStringList splitEnvArgs(const QString& s) {

	QStringList out;
	QString cur;
	QChar quote;
	for (int i = 0; i < s.size(); ++i) {
		QChar c = s[i];
		if (!quote.isNull()) {
			if (c == quote)
				quote = QChar();
			else
				cur.append(c);
		} else if (c == '\'' || c == '"') {
			quote = c;
		} else if (c.isSpace()) {
			if (!cur.isEmpty()) {
				out.append(cur);
				cur.clear();
			}
		} else {
			cur.append(c);
		}
	}
	if (!cur.isEmpty())
		out.append(cur);
	return out;
}

void RefViewOpts::loadSettings() {

	QSettings s;
	hideRemotes = s.value("view_opts/hide_remotes", false).toBool();
	hideTags = s.value("view_opts/hide_tags", false).toBool();
	hideBranches = s.value("view_opts/hide_branches", false).toBool();
	collapseChains = s.value("view_opts/collapse_chains", false).toBool();
	hideGlobs = s.value(QGit::HIDE_REFS_KEY).toStringList();
	allowGlobs = s.value("view_opts/allow_ref_patterns").toStringList();
}

void RefViewOpts::saveSettings() const {

	QSettings s;
	s.setValue("view_opts/hide_remotes", hideRemotes);
	s.setValue("view_opts/hide_tags", hideTags);
	s.setValue("view_opts/hide_branches", hideBranches);
	s.setValue("view_opts/collapse_chains", collapseChains);
	s.setValue(QGit::HIDE_REFS_KEY, hideGlobs);
	s.setValue("view_opts/allow_ref_patterns", allowGlobs);
}

void RefViewOpts::parseArgs(const QStringList& args, QStringList* remaining) {

	for (int i = 0; i < args.size(); ++i) {
		const QString& a = args[i];
		if (a == "--hide-remotes" || a == "--no-remotes") {
			hideRemotes = true;
		} else if (a == "--show-remotes") {
			hideRemotes = false;
		} else if (a == "--hide-tags" || a == "--no-tags") {
			hideTags = true;
		} else if (a == "--show-tags") {
			hideTags = false;
		} else if (a == "--hide-branches") {
			hideBranches = true;
		} else if (a == "--show-branches") {
			hideBranches = false;
		} else if (a == "--collapse-chains") {
			collapseChains = true;
		} else if (a == "--no-collapse-chains") {
			collapseChains = false;
		} else if (a == "--hide" && i + 1 < args.size()) {
			QString g = args[++i].trimmed();
			if (g.startsWith('!')) {
				QString ag = g.mid(1).trimmed();
				if (!ag.isEmpty() && !allowGlobs.contains(ag))
					allowGlobs.append(ag);
			} else if (!g.isEmpty() && !hideGlobs.contains(g)) {
				hideGlobs.append(g);
			}
		} else if (a.startsWith("--hide=")) {
			QString g = a.mid(7).trimmed();
			if (g.startsWith('!')) {
				QString ag = g.mid(1).trimmed();
				if (!ag.isEmpty() && !allowGlobs.contains(ag))
					allowGlobs.append(ag);
			} else if (!g.isEmpty() && !hideGlobs.contains(g)) {
				hideGlobs.append(g);
			}
		} else if (a == "--allow" && i + 1 < args.size()) {
			QString g = args[++i].trimmed();
			if (!g.isEmpty() && !allowGlobs.contains(g))
				allowGlobs.append(g);
		} else if (a.startsWith("--allow=")) {
			QString g = a.mid(8).trimmed();
			if (!g.isEmpty() && !allowGlobs.contains(g))
				allowGlobs.append(g);
		} else if (a == "--1st" && i + 1 < args.size()) {
			firstCommit = args[++i].trimmed();
		} else if (a.startsWith("--1st=")) {
			firstCommit = a.mid(6).trimmed();
		} else if (a == "-o") {
			firstOlder = true;
		} else if (a == "--snapshot" && i + 1 < args.size()) {
			snapshotPath = args[++i].trimmed();
		} else if (a.startsWith("--snapshot=")) {
			snapshotPath = a.mid(11).trimmed();
		} else if (remaining) {
			remaining->append(a);
		}
	}
}

QString RefViewOpts::toArgsString() const {

	QStringList parts;
	if (hideRemotes)
		parts.append("--hide-remotes");
	if (hideTags)
		parts.append("--hide-tags");
	if (hideBranches)
		parts.append("--hide-branches");
	if (collapseChains)
		parts.append("--collapse-chains");
	for (const QString& g : hideGlobs) {
		QString t = g.trimmed();
		if (t.isEmpty())
			continue;
		if (t.contains(' ') || t.contains('*') || t.contains('?'))
			parts.append(QString("--hide='%1'").arg(t));
		else
			parts.append(QString("--hide=%1").arg(t));
	}
	for (const QString& g : allowGlobs) {
		QString t = g.trimmed();
		if (t.isEmpty())
			continue;
		if (t.contains(' ') || t.contains('*') || t.contains('?'))
			parts.append(QString("--allow='%1'").arg(t));
		else
			parts.append(QString("--allow=%1").arg(t));
	}
	if (!firstCommit.isEmpty())
		parts.append(QString("--1st=%1").arg(firstCommit));
	if (firstOlder)
		parts.append("-o");
	return parts.join(' ');
}

void RefViewOpts::printEnvToStderr() const {

	QString args = toArgsString();
	fprintf(stderr, "QGIT_OPTS=\"%s\"\n", args.toLocal8Bit().constData());
	fflush(stderr);
}

RefViewOpts RefViewOpts::loadEffective(const QStringList& cliArgs) {

	RefViewOpts opts;
	opts.loadSettings();
	QByteArray env = qgetenv("QGIT_OPTS");
	if (!env.isEmpty())
		opts.parseArgs(splitEnvArgs(QString::fromLocal8Bit(env)));
	opts.parseArgs(cliArgs);
	return opts;
}

bool isRefHidden(const QString& refName, uint refType, const RefViewOpts& opts,
                 bool isCurrentBranch) {

	if (isCurrentBranch)
		return false;

	// Explicit --allow globs override --hide globs and namespace hides
	for (const QString& raw : opts.allowGlobs) {
		QString pat = raw.trimmed();
		if (!pat.isEmpty() && globMatches(refName, pat))
			return false;
	}

	// Support legacy !<glob> inside hideGlobs as well
	bool globHidden = false;
	for (const QString& raw : opts.hideGlobs) {
		QString pat = raw.trimmed();
		if (pat.isEmpty())
			continue;
		if (pat.startsWith('!')) {
			if (globMatches(refName, pat.mid(1)))
				return false;
		} else if (globMatches(refName, pat)) {
			globHidden = true;
		}
	}
	if (globHidden)
		return true;

	if (refType == Git::RMT_BRANCH && opts.hideRemotes)
		return true;
	if (refType == Git::TAG && opts.hideTags)
		return true;
	if (refType == Git::BRANCH && opts.hideBranches)
		return true;

	return false;
}

QStringList filterHiddenRefs(const QStringList& refs, uint refType, const RefViewOpts& opts,
                             const QString& currentBranch) {

	QStringList out;
	out.reserve(refs.size());
	for (const QString& r : refs) {
		bool isCur = (!currentBranch.isEmpty() && refType == Git::BRANCH && r == currentBranch);
		if (!isRefHidden(r, refType, opts, isCur))
			out.append(r);
	}
	return out;
}

bool hasVisibleRef(const ShaString& sha, const Git* git,
                   const RefViewOpts& opts) {

	uint rt = git ? git->checkRef(sha, Git::ANY_REF) : 0;
	if (!rt)
		return false;

	const uint types[] = { Git::BRANCH, Git::RMT_BRANCH, Git::TAG, Git::REF };
	QString curBrn = git->getCurrentBranchName();
	for (uint t : types) {
		if (!(rt & t))
			continue;
		QStringList names = git->getRefNames(sha, t);
		for (const QString& name : names) {
			bool isCur = (t == Git::BRANCH && name == curBrn);
			if (!isRefHidden(name, t, opts, isCur))
				return true;
		}
	}
	return false;
}

static bool isLinearInterior(const Rev* r, const Git* git,
                             const RefViewOpts& opts) {

	if (!r)
		return false;
	if (r->parentsCount() != 1)
		return false;
	if (r->children.size() != 1)
		return false;
	if (hasVisibleRef(r->sha(), git, opts))
		return false;
	return true;
}

static bool isLinearTipStart(const Rev* r) {

	// Include branch tips (0 children) as well as labelled single-child commits
	// like HEAD (child is ZERO_SHA) or a branch merged directly into a merge commit.
	return (r && r->parentsCount() == 1 && r->children.size() <= 1);
}

QVector<ChainSpan> computeChains(const FileHistory* fh, const Git* git, int minLen,
                                 const RefViewOpts& opts) {

	QVector<ChainSpan> chains;
	if (!fh || minLen < 2)
		return chains;

	const int rows = fh->rowCount();
	int runStart = -1;

	for (int i = 0; i < rows; ++i) {
		const Rev* r = fh->revAt(i);
		if (isLinearInterior(r, git, opts)) {
			if (runStart < 0)
				runStart = i;
		} else if (runStart < 0 && isLinearTipStart(r)) {
			// Allow a branch tip to start a collapsed chain so the tip label
			// and its "+N" pill share a single line.
			runStart = i;
		} else {
			if (runStart >= 0 && i - runStart >= minLen)
				chains.append(ChainSpan(runStart, i - 1));
			runStart = isLinearTipStart(r) ? i : -1;
		}
	}

	if (runStart >= 0 && rows - runStart >= minLen)
		chains.append(ChainSpan(runStart, rows - 1));

	return chains;
}

QVector<QVector<int>> computeCompactLanes(const QVector<CompactLaneNode>& nodes) {

	QVector<QVector<int>> out;
	out.reserve(nodes.size());
	Lanes lns;

	for (const CompactLaneNode& n : nodes) {
		if (lns.isEmpty())
			lns.init(n.sha);

		bool isDiscontinuity = false;
		bool isFork = lns.isFork(n.sha, isDiscontinuity);
		bool isMerge = (n.parents.size() > 1);
		bool isInitial = n.parents.isEmpty();

		if (isDiscontinuity)
			lns.changeActiveLane(n.sha);

		lns.setBoundary(n.isBoundary);

		if (isFork)
			lns.setFork(n.sha);
		if (isMerge)
			lns.setMerge(n.parents);
		if (n.isApplied)
			lns.setApplied();
		if (isInitial)
			lns.setInitial();

		QVector<int> rowLanes;
		lns.getLanes(rowLanes);
		out.append(rowLanes);

		QString nextSha = isInitial ? QString() : n.parents.first();
		lns.nextParent(nextSha);

		if (n.isApplied)
			lns.afterApplied();
		if (isMerge)
			lns.afterMerge();
		if (isFork)
			lns.afterFork();
		if (lns.isBranch())
			lns.afterBranch();
	}
	return out;
}
