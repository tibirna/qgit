/*
	Author: Marco Costalba (C) 2005-2007

	Copyright: See COPYING file that comes with this distribution
*/
#ifndef LISTVIEW_H
#define LISTVIEW_H

#include <QTreeView>
#include <QItemDelegate>
#include <QSortFilterProxyModel>
#if QT_VERSION >= 0x060000
#include <QRegularExpression>
#else
#include <QRegExp>
#endif
#include "chaincollapse.h"
#include "common.h"

class Git;
class StateInfo;
class Domain;
class FileHistory;
class ListViewProxy;
class QThread;

class ListView: public QTreeView {
Q_OBJECT
	struct DropInfo;
public:
	ListView(QWidget* parent);
	~ListView();
	void setup(Domain* d, Git* g);
	const QString shaFromAnnId(int id);
	void showIdValues();
	void scrollToCurrent(ScrollHint hint = EnsureVisible);
	void scrollToNextHighlighted(int direction);
	void scrollToNext(int direction);
	void getSelectedItems(QStringList& selectedItems);
	bool update();
	void addNewRevs(const QVector<QString>& shaVec);
	const QString currentText(int col);
	int filterRows(bool, bool, SCRef = QString(), int = -1, ShaSet* = NULL);
	const QString sha(int row) const;
	int row(SCRef sha) const;
	QString refNameAt(const QPoint &pos);
	const QString& selectedRefName() const {return lastRefName;}
	void markDiffToSha(SCRef sha);
	bool isCollapseChains() const;
	void toggleCollapseSubtree();
	bool isSubtreeCollapsed(SCRef sha) const;
	void setRefViewOpts(const RefViewOpts& opts, bool printEnv = false, bool save = false);
	const RefViewOpts& getRefViewOpts() const;

signals:
	void lanesContextMenuRequested(const QStringList&, const QStringList&);
	void applyRevisions(const QStringList& shas, const QString& remoteRepo);
	void applyPatches(const QStringList &files);
	void rebase(const QString& from, const QString& to, const QString& onto);
	void merge(const QStringList& shas, const QString& into);
	void moveRef(const QString& refName, const QString& toSHA);
	void contextMenu(const QString&, int);
	void diffTargetChanged(int); // used by new model_view integration
	void showStatusMessage(const QString&, int timeout=0);

public slots:
	void on_changeFont(const QFont& f);
	void on_keyUp();
	void on_keyDown();
	void on_toggleCollapseChains();
	void on_toggleCollapseSubtree();
	void on_shiftRight();
	void on_shiftLeft();

protected:
	virtual void mousePressEvent(QMouseEvent* e);
	virtual void mouseDoubleClickEvent(QMouseEvent* e);
	virtual void mouseMoveEvent(QMouseEvent* e);
	virtual void mouseReleaseEvent(QMouseEvent* e);
	virtual void dragEnterEvent(QDragEnterEvent* e);
	virtual void dragMoveEvent(QDragMoveEvent* e);
	virtual void dragLeaveEvent(QDragLeaveEvent* event);
	virtual void dropEvent(QDropEvent* e);
	void startDragging(QMouseEvent *e);
	QPixmap pixmapFromSelection(const QStringList &revs, const QString &ref) const;

private slots:
	void on_customContextMenuRequested(const QPoint&);
	virtual void currentChanged(const QModelIndex&, const QModelIndex&);

private:
	void setupGeometry();
	bool filterRightButtonPressed(QMouseEvent* e);
        bool getLaneParentsChildren(SCRef sha, int x, SList p, SList c);
	int getLaneType(SCRef sha, int pos) const;

	Domain* d;
	Git* git;
	StateInfo* st;
	FileHistory* fh;
	ListViewProxy* lp;
	unsigned long secs;
	bool filterNextContextMenuRequest;
	QString lastRefName; // last ref name clicked on
	DropInfo *dropInfo; // struct describing to-be-dropped content
};

class ListViewDelegate : public QItemDelegate {
	friend class ListView;
Q_OBJECT
public:
	ListViewDelegate(Git* git, ListViewProxy* lp, QObject* parent);

	virtual void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex &i) const;
	virtual QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex &i) const;
	int laneWidth() const { return 3 * laneHeight / 4; }
	void setLaneHeight(int h) { laneHeight = h; }

signals:
	void updateView();

public slots:
	void diffTargetChanged(int);

private:
	const Rev* revLookup(int row, FileHistory** fhPtr = NULL) const;
	void paintLog(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex &i) const;
	void paintGraph(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex &i) const;
	void paintGraphLane(QPainter* p, int type, int x1, int x2, const QColor& col, const QColor& activeCol, const QBrush& back) const;
	QPixmap* getTagMarks(SCRef sha, const QStyleOptionViewItem& opt) const;
	void addTextPixmap(QPixmap** pp, SCRef txt, const QStyleOptionViewItem& opt) const;
	bool changedFiles(SCRef sha) const;
	qreal dpr(void) const;

	Git* git;
	ListViewProxy* lp;
	int laneHeight;
	int diffTargetRow;
};

class SearchWorker : public QObject {
Q_OBJECT
public:
#if QT_VERSION >= 0x060000
	SearchWorker(QVector<const Rev*> revs, SCRef fl, const QRegularExpression& re, int cn);
#else
	SearchWorker(QVector<const Rev*> revs, SCRef fl, const QRegExp& re, int cn);
#endif
	void stop() { stopped.storeRelease(1); }

signals:
	void finished(const ShaSet& results);

public slots:
	void process();

private:
	bool isMatch(const Rev* r) const;

	QVector<const Rev*> revs;
	QString filterString;
#if QT_VERSION >= 0x060000
	QRegularExpression filter;
#else
	QRegExp filter;
#endif
	int colNum;
	bool isLiteral;
	QAtomicInt stopped;
};

class ListViewProxy : public QSortFilterProxyModel {
Q_OBJECT
public:
	ListViewProxy(QObject* parent, Domain* d, Git* g);
	~ListViewProxy();
	int setFilter(bool isOn, bool highlight, SCRef filter, int colNum, ShaSet* s);
	bool isHighlighted(int row) const;
	void setCollapseChains(bool on);
	bool isCollapseChains() const { return chainsCollapsed; }
	void setRefViewOpts(const RefViewOpts& opts, bool printEnv = false, bool save = false);
	const RefViewOpts& getRefViewOpts() const { return viewOpts; }
	bool isChainRow(int proxyRow) const;
	const ChainSpan* chainAt(int proxyRow) const;
	const ChainSpan* expandedChainAt(int proxyRow) const;
	int subtreeHiddenCountAt(int proxyRow, QString* baseShaOut = nullptr) const;
	bool isSubtreeCollapsed(SCRef sha) const { return collapsedSubtrees.contains(sha); }
	int toggleSubtreeAt(int proxyRow);
	int chainMatchCount(const ChainSpan& span) const;
	bool chainBaseInfo(const ChainSpan& span, QString* labelOut, QString* shaOut, QString* subjectOut = nullptr) const;
	const QVector<int>* compactLanesAt(int proxyRow) const;
	int toggleChainAt(int proxyRow);
	virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const;

protected:
	virtual bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const;

private slots:
	void onSearchFinished(const ShaSet& results);
	void onTreeIndexed();
	void onSourceModelReset();

private:
	void clearWorker();
	void rebuildChainIndex();
	void rebuildSubtreeIndex();
	void rebuildHiddenRefCommits();
	void rebuildCompactLanes();
	bool hasActiveRefHides() const;
	bool needsProxy() const;
	const ChainSpan* chainForSourceRow(int sourceRow) const;
	bool isHiddenByChain(int sourceRow) const;
	bool isMatch(int row) const;
	bool isMatch(SCRef sha) const;
	bool isMatch(const Rev* r) const;

	Domain* d;
	Git* git;
	bool isHighLight;
	bool isParallelSearch;
	bool hasSearchResults;
	bool filterActive;
	bool chainsCollapsed;
	QVector<ChainSpan> chains;
	QVector<int> sourceToChain;
	QVector<bool> chainExpanded;
	QVector<QVector<int>> compactLanes;
	QSet<QString> expandedChains;
	QSet<QString> collapsedSubtrees;
	QHash<QString, int> subtreeHiddenCount;
	QHash<QString, QString> subtreeBaseSha;
	QVector<bool> hiddenBySubtree;
	QVector<bool> hiddenByRef;
	int hiddenByRefCount;
	RefViewOpts viewOpts;
#if QT_VERSION >= 0x060000
	QRegularExpression filter;
#else
	QRegExp filter;
#endif
	QString filterString;
	int colNum;
	ShaSet shaSet;
	SearchWorker* worker;
	QThread* workerThread;
};

#endif
