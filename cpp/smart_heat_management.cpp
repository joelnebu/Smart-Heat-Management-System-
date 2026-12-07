/*
 * =====================================================================
 *  Smart Heat Management System - Heat-safety break planning for construction sites
 *  "Heat apps tell workers to take a break.
 *   It decides who rests, when, and where."
 * ---------------------------------------------------------------------
 *  Course   : DBTE 7544 Data Structures - CA4 (Fall 2026)
 *  Student  : Joel Nebu  |  PRN 25070721007
 *  Program  : B.Tech Computer Engineering, SIU Dubai
 *
 *  Compile  : g++ -std=c++17 -O2 -Wall -Wextra -o smart_heat smart_heat_management.cpp
 *  Run      : ./smart_heat          (Windows: smart_heat.exe)
 *
 *  Every 15 minutes the site supervisor asks the system to plan a
 *  "break round". The system:
 *    1. sends anyone who has been in the sun too long to rest NOW,
 *    2. sends the next few workers on a fair rota (round robin),
 *    3. routes each of them to the nearest shade point with space,
 *    4. enforces the UAE midday break (15 Jun - 15 Sep, 12:30-15:00),
 *    5. flags zones of the site that are too far from any shade.
 *
 *   Site job                               Data structure        CLO
 *   -------------------------------------  -------------------   -----
 *   Worker register that changes daily     Singly linked list    1, 4
 *   Break log you can scroll / undo        Doubly linked list    4
 *   Fair break rota (round robin)          Circular linked list  4
 *   Instant lookup by worker ID            Binary search tree    5
 *   Site map: nearest shade, shade gaps,   Graph + BFS / DFS     5
 *   zones cut off by closed paths
 *   Finding and ranking workers            Linear/Binary search,
 *                                          Bubble/Insertion sort 3
 *   Measuring all of the above             Big-O + live counters 2
 *
 *  Rules used:
 *    - UAE midday break (MoHRE): no outdoor work in direct sunlight
 *      from 12:30 to 15:00, 15 June to 15 September. Employers must
 *      provide shaded rest areas.
 *    - Heat limits (minutes in the sun before a break) are EXAMPLE
 *      site-policy values set by the safety officer; they are kept as
 *      constants so they can be changed.
 *  All worker data in this program is fictional.
 * =====================================================================
 */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <queue>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace std;

static const int ROUND_MIN     = 15;   // one break round = 15 minutes
static const int ROTA_SLOTS    = 4;    // extra rota breaks per round
static const int MAX_WALK_HOPS = 2;    // shade should be within 2 links

/* =====================================================================
 *  SECTION 0 - Small input/output helpers
 * ===================================================================== */

static string trim(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static string toLower(string s) {
    for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

static string readLine(const string& prompt) {
    cout << prompt;
    string s;
    if (!getline(cin, s)) {                  // end of input (e.g. piped test file)
        cout << "\n[Input ended - closing Smart Heat Management System]\n";
        exit(0);
    }
    return trim(s);
}

static string readNonEmpty(const string& prompt) {
    while (true) {
        string s = readLine(prompt);
        if (!s.empty()) return s;
        cout << "  This field cannot be empty.\n";
    }
}

static int readInt(const string& prompt, int lo, int hi) {
    while (true) {
        string s = readLine(prompt);
        try {
            size_t pos = 0;
            long v = stol(s, &pos);
            if (pos == s.size() && v >= lo && v <= hi) return static_cast<int>(v);
        } catch (...) { /* fall through to the error message */ }
        cout << "  Please enter a whole number from " << lo << " to " << hi << ".\n";
    }
}

static char readCrew(const string& prompt) {
    while (true) {
        string s = readLine(prompt);
        if (s.size() == 1 && isalpha(static_cast<unsigned char>(s[0])))
            return static_cast<char>(toupper(static_cast<unsigned char>(s[0])));
        cout << "  Please enter one letter (A-Z).\n";
    }
}

static bool readYesNo(const string& prompt) {
    while (true) {
        string s = toLower(readLine(prompt + " (y/n): "));
        if (s == "y" || s == "yes") return true;
        if (s == "n" || s == "no") return false;
    }
}

static void pauseScreen() { readLine("\nPress Enter to continue..."); }

static void banner(const string& title) {
    cout << "\n" << string(78, '=') << "\n  " << title << "\n" << string(78, '=') << "\n";
}

static string cut(const string& s, size_t n) {
    return s.size() <= n ? s : s.substr(0, n - 3) + "...";
}

static string timeText(int minutes) {
    int h = (minutes / 60) % 24, m = minutes % 60;
    string s = (h < 10 ? "0" : "") + to_string(h) + ":" + (m < 10 ? "0" : "") + to_string(m);
    return s;
}

/* =====================================================================
 *  SECTION 1 - Heat rules
 * ---------------------------------------------------------------------
 *  Midday break (UAE law): 15 June - 15 September, 12:30 - 15:00,
 *  no outdoor work in direct sunlight.
 *  Heat limit (site policy, example values): the hotter it is, the
 *  sooner a worker must rest.
 *     below 35 C : break due after 60 min in the sun
 *     35 - 39 C  : break due after 45 min
 *     40 C +     : break due after 30 min
 * ===================================================================== */

static bool inMiddayBreakSeason(int month, int day) {
    int md = month * 100 + day;                  // e.g. 15 June = 615
    return md >= 615 && md <= 915;
}

static bool inMiddayBreakHours(int minutes) {
    return minutes >= 12 * 60 + 30 && minutes < 15 * 60;
}

static int sunLimit(int tempC) { return tempC >= 40 ? 30 : (tempC >= 35 ? 45 : 60); }

static string bandName(int tempC) {
    return tempC >= 40 ? "EXTREME heat" : (tempC >= 35 ? "HIGH heat" : "Moderate heat");
}

/* =====================================================================
 *  SECTION 2 - The Worker record
 * ===================================================================== */

struct Worker {
    int    id = 0;
    string name;
    char   crew = 'A';
    int    zone = 0;          // index into the site map
    int    sunMin = 0;        // total minutes in the sun today
    int    sinceRest = 0;     // minutes in the sun since the last break
    int    breaks = 0;        // breaks taken today
};

/* =====================================================================
 *  SECTION 3 - CLO5 : SITE MAP GRAPH (adjacency list) + BFS / DFS
 * ---------------------------------------------------------------------
 *  Vertices = zones of the site (towers, roof, yards, pits ...).
 *  Some zones are REST POINTS (rest cabin, shade tents) with a
 *  capacity. Edges = walking paths between zones. Stored as an
 *  adjacency list vector< vector<int> >: space O(V + E).
 *
 *  BFS (single source)  -> from a worker's zone, the nearest rest
 *                          point with free space; the route to it.
 *  BFS (multi-source)   -> start from ALL rest points at once: how far
 *                          every zone is from shade. Zones more than
 *                          2 links away are SHADE GAPS.
 *  DFS                  -> which zones can still reach shade when a
 *                          path is closed (crane lift, excavation);
 *                          connected components.
 *  All: O(V + E) time, O(V) extra space.
 *  Note: BFS counts links (hops), not metres. Real walking distance
 *  would need weighted edges and Dijkstra's algorithm (future work).
 * ===================================================================== */

class SiteMap {
    vector<string>      names;
    vector<int>         cap;          // 0 = not a rest point
    vector<vector<int>> adj;
    int edges = 0;

    void dfsRec(int u, vector<bool>& seen, vector<int>& order) const {
        seen[u] = true;
        order.push_back(u);
        for (int w : adj[u]) if (!seen[w]) dfsRec(w, seen, order);
    }

public:
    int  size() const { return static_cast<int>(names.size()); }
    int  edgeCount() const { return edges; }
    const string& name(int i) const { return names[i]; }
    bool isRest(int z) const { return cap[z] > 0; }
    int  capacity(int z) const { return cap[z]; }
    vector<int> capacities() const { return cap; }
    int  totalCapacity() const { return accumulate(cap.begin(), cap.end(), 0); }
    int  restPointCount() const { int c = 0; for (int x : cap) if (x > 0) ++c; return c; }

    int addZone(const string& n, int capacity = 0) {
        names.push_back(n); cap.push_back(capacity); adj.emplace_back();
        return size() - 1;
    }
    void setRestPoint(int z, int capacity) { cap[z] = capacity; }

    bool hasPath(int u, int v) const { return find(adj[u].begin(), adj[u].end(), v) != adj[u].end(); }
    bool addPath(int u, int v) {
        if (u == v || hasPath(u, v)) return false;
        adj[u].push_back(v); adj[v].push_back(u); ++edges;
        return true;
    }
    bool closePath(int u, int v) {
        if (!hasPath(u, v)) return false;
        adj[u].erase(find(adj[u].begin(), adj[u].end(), v));
        adj[v].erase(find(adj[v].begin(), adj[v].end(), u));
        --edges;
        return true;
    }

    string label(int z) const {
        return isRest(z) ? names[z] + " [shade " + to_string(cap[z]) + "]" : names[z];
    }

    void printZones() const {
        for (int i = 0; i < size(); ++i) {
            cout << "  " << setw(2) << right << i + 1 << ". " << left << setw(18) << cut(names[i], 17);
            if (i % 4 == 3) cout << "\n";
        }
        if (size() % 4) cout << "\n";
    }

    void display(const vector<int>& workersPerZone) const {
        cout << "  Zones: " << size() << "   Paths: " << edges << "   Rest points: " << restPointCount()
             << " (total " << totalCapacity() << " places)\n\n";
        for (int i = 0; i < size(); ++i) {
            cout << "  " << left << setw(27) << cut(label(i), 26) << "(" << setw(2) << right << workersPerZone[i]
                 << " workers) -> " << left;
            for (size_t j = 0; j < adj[i].size(); ++j) { if (j) cout << ", "; cout << names[adj[i][j]]; }
            cout << "\n";
        }
    }

    // Single-source BFS. dist = -1 means unreachable.           O(V + E)
    vector<int> bfs(int s, vector<int>& dist, vector<int>& parent) const {
        dist.assign(size(), -1);
        parent.assign(size(), -1);
        vector<int> order;
        queue<int> q;
        dist[s] = 0;
        q.push(s);
        while (!q.empty()) {
            int u = q.front(); q.pop();
            order.push_back(u);
            for (int w : adj[u]) {
                if (dist[w] == -1) { dist[w] = dist[u] + 1; parent[w] = u; q.push(w); }
            }
        }
        return order;
    }

    // Multi-source BFS from every rest point at once.             O(V + E)
    // dist[z] = links from zone z to its nearest rest point; nearest[z] = which one.
    vector<int> distToShade(vector<int>& nearest) const {
        vector<int> dist(size(), -1);
        nearest.assign(size(), -1);
        queue<int> q;
        for (int z = 0; z < size(); ++z)
            if (isRest(z)) { dist[z] = 0; nearest[z] = z; q.push(z); }
        while (!q.empty()) {
            int u = q.front(); q.pop();
            for (int w : adj[u]) {
                if (dist[w] == -1) { dist[w] = dist[u] + 1; nearest[w] = nearest[u]; q.push(w); }
            }
        }
        return dist;
    }

    string routeText(const vector<int>& parent, int t) const {
        vector<int> p;
        for (int x = t; x != -1; x = parent[x]) p.push_back(x);
        reverse(p.begin(), p.end());
        string s;
        for (size_t i = 0; i < p.size(); ++i) { if (i) s += " -> "; s += names[p[i]]; }
        return s;
    }

    vector<int> dfsReach(int s) const {                            // O(V + E)
        vector<bool> seen(size(), false);
        vector<int> order;
        dfsRec(s, seen, order);
        return order;
    }

    int components(vector<int>& compId) const {                    // O(V + E)
        compId.assign(size(), -1);
        int c = 0;
        for (int i = 0; i < size(); ++i) {
            if (compId[i] != -1) continue;
            for (int u : dfsReach(i)) compId[u] = c;
            ++c;
        }
        return c;
    }
};

/* =====================================================================
 *  SECTION 4 - CLO1 + CLO4 : SINGLY LINKED LIST (worker register)
 * ---------------------------------------------------------------------
 *  WHY A LINKED LIST AND NOT A STATIC ARRAY?
 *   - Size: crews change every day (new hires, transfers, sub-
 *     contractors). A static array "Worker list[200]" is full at 201
 *     and wastes memory when mostly empty. A linked list allocates one
 *     node per worker.
 *   - Removing worker k from an array shifts n-k records (O(n)). In a
 *     linked list we change ONE pointer after finding the node.
 *   - Stable addresses: nodes never move, so the BST index and the
 *     break rota can safely point at a worker.
 *   - Trade-off: no random access (list[i] is O(n)). Lookup by ID uses
 *     the BST; binary search uses a sorted array copy.
 *
 *   append (tail pointer) O(1)   remove by ID O(n)   traverse O(n)
 * ===================================================================== */

class WorkerRegister {
    struct Node {
        Worker data;
        Node*  next;
        explicit Node(const Worker& w) : data(w), next(nullptr) {}
    };
    Node* head = nullptr;
    Node* tail = nullptr;
    int   count = 0;

public:
    WorkerRegister() = default;
    WorkerRegister(const WorkerRegister&) = delete;
    WorkerRegister& operator=(const WorkerRegister&) = delete;
    ~WorkerRegister() { while (head) { Node* t = head; head = head->next; delete t; } }

    int size() const { return count; }

    Worker* append(const Worker& w) {                      // O(1)
        Node* n = new Node(w);
        if (!head) head = tail = n;
        else { tail->next = n; tail = n; }
        ++count;
        return &n->data;
    }

    bool remove(int id) {                                  // O(n) find, O(1) unlink
        Node* prev = nullptr;
        Node* cur = head;
        while (cur && cur->data.id != id) { prev = cur; cur = cur->next; }
        if (!cur) return false;
        if (prev) prev->next = cur->next; else head = cur->next;
        if (cur == tail) tail = prev;
        delete cur;
        --count;
        return true;
    }

    Worker* linearFindId(int id, long long& comps) {        // LINEAR SEARCH O(n)
        for (Node* p = head; p; p = p->next) { ++comps; if (p->data.id == id) return &p->data; }
        return nullptr;
    }

    vector<Worker*> linearFindCrew(char crew, long long& comps) {   // O(n)
        vector<Worker*> hits;
        for (Node* p = head; p; p = p->next) { ++comps; if (p->data.crew == crew) hits.push_back(&p->data); }
        return hits;
    }

    vector<Worker*> linearFindName(const string& kw, long long& comps) {   // O(n * m)
        vector<Worker*> hits;
        string k = toLower(kw);
        for (Node* p = head; p; p = p->next) {
            ++comps;
            if (toLower(p->data.name).find(k) != string::npos) hits.push_back(&p->data);
        }
        return hits;
    }

    vector<Worker> toArray() const {                       // O(n) time and space
        vector<Worker> v;
        v.reserve(count);
        for (Node* p = head; p; p = p->next) v.push_back(p->data);
        return v;
    }

    // Re-link nodes in a new order WITHOUT moving data - pointers stay valid
    void relinkInOrder(const vector<int>& idOrder) {
        unordered_map<int, Node*> byId;
        for (Node* p = head; p; p = p->next) byId[p->data.id] = p;
        Node* newHead = nullptr;
        Node* last = nullptr;
        for (int id : idOrder) {
            auto it = byId.find(id);
            if (it == byId.end()) continue;
            Node* n = it->second;
            n->next = nullptr;
            if (!newHead) newHead = n; else last->next = n;
            last = n;
        }
        head = newHead;
        tail = last;
    }

    template <class F> void forEach(F f) { for (Node* p = head; p; p = p->next) f(p->data); }
};

static void printWorkerHeader() {
    cout << left << setw(7) << "ID" << setw(18) << "Name" << setw(6) << "Crew" << setw(18) << "Zone" << setw(9)
         << "Sun min" << setw(12) << "Since rest" << "Breaks\n" << string(76, '-') << "\n";
}

static void printWorker(const Worker& w, const SiteMap& site) {
    cout << left << setw(7) << w.id << setw(18) << cut(w.name, 17) << setw(6) << w.crew << setw(18)
         << cut(site.name(w.zone), 17) << setw(9) << w.sunMin << setw(12) << w.sinceRest << w.breaks << "\n";
}

/* =====================================================================
 *  SECTION 5 - CLO4 : DOUBLY LINKED LIST (break log)
 * ---------------------------------------------------------------------
 *  Every break is recorded. prev AND next pointers let the supervisor
 *  scroll the log both ways and undo a break from the latest round in
 *  O(1). Each record keeps the worker's previous exposure so undo
 *  restores it exactly. This log is also the evidence of compliance.
 *   append O(1)   undo (remove tail) O(1)   step prev/next O(1)
 * ===================================================================== */

struct BreakRecord {
    int    no = 0;
    int    round = 0;
    int    time = 0;          // minutes since midnight
    int    workerId = 0;
    string workerName;
    string restPoint;
    string reason;            // PRIORITY, ROTA or MIDDAY
    int    hops = 0;
    int    prevSince = 0;     // for undo
    int    prevSun = 0;       // for undo
};

class BreakLog {
    struct Node {
        BreakRecord r;
        Node* prev = nullptr;
        Node* next = nullptr;
    };
    Node* head = nullptr;
    Node* tail = nullptr;
    int   count = 0;
    int   nextNo = 1;

    static void printRec(const BreakRecord& r) {
        cout << "  #" << left << setw(4) << r.no << "R" << setw(4) << r.round << timeText(r.time) << "  "
             << setw(9) << r.reason << setw(6) << r.workerId << setw(17) << cut(r.workerName, 16) << "-> "
             << r.restPoint << " (" << r.hops << " hop" << (r.hops == 1 ? "" : "s") << ")\n";
    }

public:
    BreakLog() = default;
    BreakLog(const BreakLog&) = delete;
    BreakLog& operator=(const BreakLog&) = delete;
    ~BreakLog() { while (head) { Node* t = head; head = head->next; delete t; } }

    int size() const { return count; }

    void append(BreakRecord r) {                           // O(1)
        r.no = nextNo++;
        Node* n = new Node;
        n->r = r;
        n->prev = tail;
        if (tail) tail->next = n; else head = n;
        tail = n;
        ++count;
    }

    const BreakRecord* last() const { return tail ? &tail->r : nullptr; }

    void popLast() {                                       // O(1) thanks to prev
        if (!tail) return;
        Node* old = tail;
        tail = tail->prev;
        if (tail) tail->next = nullptr; else head = nullptr;
        delete old;
        --count;
    }

    void showForward() const {
        if (!head) { cout << "  (no breaks logged yet)\n"; return; }
        cout << "  Oldest -> Newest (following next pointers)\n";
        for (Node* p = head; p; p = p->next) printRec(p->r);
    }
    void showBackward() const {
        if (!tail) { cout << "  (no breaks logged yet)\n"; return; }
        cout << "  Newest -> Oldest (following prev pointers)\n";
        for (Node* p = tail; p; p = p->prev) printRec(p->r);
    }
    void showForWorker(int id) const {                     // walk backwards, O(n)
        int c = 0;
        for (Node* p = tail; p; p = p->prev) if (p->r.workerId == id) { printRec(p->r); ++c; }
        if (!c) cout << "  No breaks logged for this worker.\n";
    }

    void browse() const {
        if (!head) { cout << "  (no breaks logged yet)\n"; return; }
        Node* cur = tail;
        while (true) {
            cout << "\n  Cursor at:";
            printRec(cur->r);
            cout << "  [p] previous  [n] next  [f] first  [l] last  [q] quit\n";
            string c = toLower(readLine("  > "));
            if (c == "p") { if (cur->prev) cur = cur->prev; else cout << "  Already at the oldest record.\n"; }
            else if (c == "n") { if (cur->next) cur = cur->next; else cout << "  Already at the newest record.\n"; }
            else if (c == "f") cur = head;
            else if (c == "l") cur = tail;
            else if (c == "q") return;
        }
    }
};

/* =====================================================================
 *  SECTION 6 - CLO4 : CIRCULAR LINKED LIST (fair break rota)
 * ---------------------------------------------------------------------
 *  All workers sit in a ring. Each round the rota hands out a few
 *  extra breaks: it takes the worker at the front, then the ring
 *  ROTATES so the next person is first next time. Nobody is skipped
 *  forever, and nobody gets every break: round robin, like a clock.
 *  Only a tail pointer is kept; tail->next is the front.
 *    add O(1)   front O(1)   rotate O(1)   remove a worker O(n)
 * ===================================================================== */

class BreakRota {
    struct Node {
        Worker* w;
        Node*   next = nullptr;
    };
    Node* tail = nullptr;
    int   count = 0;

public:
    BreakRota() = default;
    BreakRota(const BreakRota&) = delete;
    BreakRota& operator=(const BreakRota&) = delete;
    ~BreakRota() {
        while (tail) {
            Node* f = tail->next;
            if (f == tail) tail = nullptr; else tail->next = f->next;
            delete f;
        }
    }

    int  size() const { return count; }
    bool empty() const { return tail == nullptr; }

    void add(Worker* w) {                                  // O(1): insert at the back
        Node* n = new Node{w};
        if (!tail) { n->next = n; tail = n; }
        else { n->next = tail->next; tail->next = n; tail = n; }
        ++count;
    }

    Worker* front() const { return tail ? tail->next->w : nullptr; }

    void rotate() { if (tail) tail = tail->next; }         // O(1)

    bool remove(int id) {                                  // O(n)
        if (!tail) return false;
        Node* prev = tail;
        Node* cur = tail->next;
        for (int i = 0; i < count; ++i) {
            if (cur->w->id == id) {
                if (cur == prev) tail = nullptr;           // last node in the ring
                else {
                    prev->next = cur->next;
                    if (cur == tail) tail = prev;
                }
                delete cur;
                --count;
                return true;
            }
            prev = cur;
            cur = cur->next;
        }
        return false;
    }

    void display() const {
        if (!tail) { cout << "  (rota is empty)\n"; return; }
        cout << "  NEXT ON THE ROTA -> ";
        Node* p = tail->next;
        int i = 0;
        do {
            if (i % 4 == 0) cout << "\n   ";
            cout << left << setw(19) << cut(p->w->name, 13) + " (" + to_string(p->w->sinceRest) + ")";
            p = p->next;
            ++i;
        } while (p != tail->next);
        cout << "\n  -> back to the front (circular). Number = minutes since last rest.\n";
    }
};

/* =====================================================================
 *  SECTION 7 - CLO5 : BINARY SEARCH TREE (index by unique worker ID)
 * ---------------------------------------------------------------------
 *  left < node < right. Each node stores the ID and a POINTER to the
 *  worker in the linked list - no data is duplicated.
 *   insert/search/delete: O(log n) average, O(n) worst (sorted input)
 *   in-order walk: O(n), gives IDs in ascending order
 * ===================================================================== */

class WorkerBST {
    struct Node {
        int     key;
        Worker* worker;
        Node*   left = nullptr;
        Node*   right = nullptr;
        Node(int k, Worker* w) : key(k), worker(w) {}
    };
    Node* root = nullptr;
    int   count = 0;

    static void destroy(Node* n) { if (!n) return; destroy(n->left); destroy(n->right); delete n; }
    static int heightOf(const Node* n) { return n ? 1 + max(heightOf(n->left), heightOf(n->right)) : 0; }
    static void inorder(const Node* n, vector<Worker*>& out) {
        if (!n) return;
        inorder(n->left, out); out.push_back(n->worker); inorder(n->right, out);
    }
    static void drawSideways(const Node* n, int depth) {
        if (!n) return;
        drawSideways(n->right, depth + 1);
        cout << "    " << string(depth * 7, ' ') << n->key << "\n";
        drawSideways(n->left, depth + 1);
    }
    static Node* removeRec(Node* n, int key, bool& removed) {
        if (!n) return nullptr;
        if (key < n->key)      n->left = removeRec(n->left, key, removed);
        else if (key > n->key) n->right = removeRec(n->right, key, removed);
        else {
            removed = true;
            if (!n->left)  { Node* r = n->right; delete n; return r; }   // 0 or 1 child
            if (!n->right) { Node* l = n->left;  delete n; return l; }
            Node* succ = n->right;                                       // 2 children:
            while (succ->left) succ = succ->left;                        // in-order successor
            n->key = succ->key;
            n->worker = succ->worker;
            bool dummy = false;
            n->right = removeRec(n->right, succ->key, dummy);
        }
        return n;
    }

public:
    WorkerBST() = default;
    WorkerBST(const WorkerBST&) = delete;
    WorkerBST& operator=(const WorkerBST&) = delete;
    ~WorkerBST() { destroy(root); }

    int size() const { return count; }
    int height() const { return heightOf(root); }

    bool insert(Worker* w) {                              // iterative, rejects duplicates
        Node** link = &root;
        while (*link) {
            if (w->id == (*link)->key) return false;
            link = (w->id < (*link)->key) ? &(*link)->left : &(*link)->right;
        }
        *link = new Node(w->id, w);
        ++count;
        return true;
    }

    Worker* search(int key, vector<int>& path) const {
        Node* cur = root;
        while (cur) {
            path.push_back(cur->key);
            if (key == cur->key) return cur->worker;
            cur = (key < cur->key) ? cur->left : cur->right;
        }
        return nullptr;
    }

    Worker* find(int key) const { vector<int> p; return search(key, p); }

    bool remove(int key) {
        bool removed = false;
        root = removeRec(root, key, removed);
        if (removed) --count;
        return removed;
    }

    vector<Worker*> inorderList() const { vector<Worker*> v; inorder(root, v); return v; }

    void draw() const {
        if (!root) { cout << "  (tree is empty)\n"; return; }
        cout << "  (rotated 90 degrees: root on the left, right subtree on top)\n\n";
        drawSideways(root, 0);
    }
};

/* =====================================================================
 *  SECTION 8 - CLO2 + CLO3 : SEARCHING AND SORTING (with live counters)
 * ===================================================================== */

struct Metrics {
    long long comparisons = 0;
    long long moves = 0;               // swaps (bubble) or shifts (insertion)
    double    ms = 0.0;
};

enum class SortKey { ID, NAME, SUN };

static string keyName(SortKey k) {
    return k == SortKey::ID ? "Worker ID" : (k == SortKey::NAME ? "Name" : "Most sun exposure first");
}

static int compareWorkers(const Worker& a, const Worker& b, SortKey k) {
    switch (k) {
        case SortKey::ID:
            return (a.id > b.id) - (a.id < b.id);
        case SortKey::NAME: {
            int c = toLower(a.name).compare(toLower(b.name));
            if (c != 0) return c < 0 ? -1 : 1;
            return (a.id > b.id) - (a.id < b.id);
        }
        case SortKey::SUN:                                  // most exposed first, then ID
            if (a.sunMin != b.sunMin) return a.sunMin > b.sunMin ? -1 : 1;
            return (a.id > b.id) - (a.id < b.id);
    }
    return 0;
}

using Clock = chrono::steady_clock;
static double msSince(Clock::time_point t0) {
    return chrono::duration<double, milli>(Clock::now() - t0).count();
}

/*  BUBBLE SORT (with early-exit flag)
 *  Swap neighbouring pairs that are out of order; after pass i the
 *  i-th largest item is in its final place.
 *  Best O(n)  Avg/Worst O(n^2)  Space O(1)  Stable                   */
static void bubbleSort(vector<Worker>& a, SortKey k, Metrics& m) {
    auto t0 = Clock::now();
    size_t n = a.size();
    for (size_t pass = 0; pass + 1 < n; ++pass) {
        bool swapped = false;
        for (size_t j = 0; j + 1 < n - pass; ++j) {
            ++m.comparisons;
            if (compareWorkers(a[j], a[j + 1], k) > 0) { swap(a[j], a[j + 1]); ++m.moves; swapped = true; }
        }
        if (!swapped) break;
    }
    m.ms = msSince(t0);
}

/*  INSERTION SORT
 *  Grow a sorted prefix; shift larger items right and drop the key
 *  into the gap (like sorting playing cards in your hand).
 *  Best O(n)  Avg/Worst O(n^2)  Space O(1)  Stable; ideal for the
 *  small "break due" list ranked every round.                        */
static void insertionSort(vector<Worker>& a, SortKey k, Metrics& m) {
    auto t0 = Clock::now();
    for (size_t i = 1; i < a.size(); ++i) {
        Worker key = a[i];
        size_t j = i;
        while (j > 0) {
            ++m.comparisons;
            if (compareWorkers(a[j - 1], key, k) > 0) { a[j] = a[j - 1]; ++m.moves; --j; }
            else break;
        }
        a[j] = key;
    }
    m.ms = msSince(t0);
}

// Insertion sort of worker POINTERS: most minutes since rest first, then most sun.
static void rankByUrgency(vector<Worker*>& v) {
    for (size_t i = 1; i < v.size(); ++i) {
        Worker* key = v[i];
        size_t j = i;
        auto before = [](const Worker* x, const Worker* y) {
            if (x->sinceRest != y->sinceRest) return x->sinceRest > y->sinceRest;
            if (x->sunMin != y->sunMin) return x->sunMin > y->sunMin;
            return x->id < y->id;
        };
        while (j > 0 && before(key, v[j - 1])) { v[j] = v[j - 1]; --j; }
        v[j] = key;
    }
}

/*  LINEAR SEARCH: Best O(1)  Avg/Worst O(n)  Space O(1)              */
static int linearSearchId(const vector<Worker>& a, int id, long long& comps) {
    for (size_t i = 0; i < a.size(); ++i) { ++comps; if (a[i].id == id) return static_cast<int>(i); }
    return -1;
}

/*  BINARY SEARCH: array MUST be sorted by ID. Halves the range each
 *  step.  Best O(1)  Avg/Worst O(log n)  Space O(1) (iterative)      */
static int binarySearchId(const vector<Worker>& a, int id, long long& comps) {
    int lo = 0, hi = static_cast<int>(a.size()) - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;       // avoids integer overflow
        ++comps;
        if (a[mid].id == id) return mid;
        if (a[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

/* =====================================================================
 *  SECTION 9 - The main system class: ties every structure together
 * ===================================================================== */

class SmartHeatSystem {
    WorkerRegister workers;    // SLL - owns worker data
    WorkerBST      index;      // BST - points into the SLL
    BreakLog       log;        // DLL
    BreakRota      rota;       // CLL - points into the SLL
    SiteMap        site;       // graph
    vector<pair<int, int>> closedPaths;
    int month = 7, day = 10;   // 10 July: inside the midday-break season
    int clock = 10 * 60;       // 10:00
    int tempC = 41;
    int roundNo = 0;

    Worker* askWorker(const string& prompt) {
        int id = readInt(prompt, 1, 999999);
        Worker* w = index.find(id);
        if (!w) cout << "  No worker with ID " << id << ".\n";
        return w;
    }
    int askZone(const string& prompt) {
        site.printZones();
        return readInt(prompt, 1, site.size()) - 1;
    }
    vector<int> workersPerZone() {
        vector<int> c(site.size(), 0);
        workers.forEach([&](Worker& w) { ++c[w.zone]; });
        return c;
    }
    bool middayBreakNow() const { return inMiddayBreakSeason(month, day) && inMiddayBreakHours(clock); }
    string dateText() const {
        static const char* M[] = {"", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        return to_string(day) + " " + M[month];
    }

public:
    bool addWorker(const Worker& w) {
        if (index.find(w.id)) return false;              // uniqueness check O(log n)
        Worker* stored = workers.append(w);
        index.insert(stored);
        rota.add(stored);
        return true;
    }

    void seed() {
        site.addZone("Site Gate");          // 0
        site.addZone("Rest Cabin", 6);      // 1  cooled cabin
        site.addZone("Tower A Ground");     // 2
        site.addZone("Tower A Level 5");    // 3
        site.addZone("Tower A Roof");       // 4
        site.addZone("Tower B Ground");     // 5
        site.addZone("Tower B Level 3");    // 6
        site.addZone("Car Park Slab");      // 7
        site.addZone("Rebar Yard");         // 8
        site.addZone("Shade Tent 1", 4);    // 9
        site.addZone("Crane Base");         // 10
        site.addZone("Excavation Pit");     // 11
        site.addZone("Material Store");     // 12
        site.addZone("Shade Tent 2", 4);    // 13
        site.addZone("Landscaping");        // 14
        const int paths[][2] = {{0, 1}, {0, 2}, {0, 12}, {2, 3}, {3, 4}, {2, 9}, {2, 7}, {9, 7},
                                {7, 5}, {5, 6}, {5, 13}, {7, 8}, {8, 10}, {10, 11}, {11, 14}, {12, 8}};
        for (const auto& p : paths) site.addPath(p[0], p[1]);

        // Fictional workers at 10:00. Fields: id, name, crew, zone, sunMin, sinceRest, breaks
        const Worker data[] = {
            {5050, "Ravi Kumar", 'A', 4, 150, 45, 2},      {5012, "Mohammed Aslam", 'A', 4, 135, 30, 3},
            {5071, "Suresh Pillai", 'A', 4, 120, 15, 3},   {5033, "Imran Khan", 'A', 4, 105, 0, 4},
            {5094, "Arjun Das", 'B', 11, 150, 60, 2},      {5026, "Bilal Ahmed", 'B', 11, 120, 15, 3},
            {5081, "Rajesh Nair", 'B', 11, 90, 0, 4},      {5018, "Tariq Hussain", 'B', 10, 135, 30, 2},
            {5062, "Manoj Singh", 'B', 10, 105, 15, 3},    {5045, "Abdul Rahman", 'C', 8, 120, 45, 2},
            {5099, "Deepak Yadav", 'C', 8, 90, 15, 4},     {5007, "Faisal Iqbal", 'C', 8, 75, 0, 5},
            {5058, "Sanjay Patil", 'C', 6, 135, 30, 2},    {5039, "Nadeem Akhtar", 'C', 6, 105, 15, 3},
            {5077, "Prakash Rao", 'C', 6, 90, 0, 4},       {5021, "Hamid Ali", 'D', 7, 120, 15, 3},
            {5066, "Vinod Kumar", 'D', 7, 105, 0, 4},      {5003, "Shahid Mehmood", 'D', 7, 150, 15, 2},
            {5085, "Anil Thomas", 'D', 3, 135, 15, 2},     {5042, "Kamal Hossain", 'D', 3, 120, 0, 3},
            {5029, "Ramesh Babu", 'A', 3, 90, 30, 4},      {5091, "Javed Iqbal", 'B', 14, 165, 75, 1},
            {5015, "Gopal Shetty", 'C', 14, 120, 15, 3},   {5068, "Rashid Mia", 'D', 12, 60, 0, 5},
        };
        for (const Worker& w : data) addWorker(w);
    }

    void dashboard() {
        int limit = sunLimit(tempC), overdue = 0;
        workers.forEach([&](Worker& w) { if (w.sinceRest >= limit) ++overdue; });
        cout << "  " << dateText() << "  " << timeText(clock) << "  |  " << tempC << " C (" << bandName(tempC)
             << ": break after " << limit << " min)  |  Workers: " << workers.size() << "  | Break due now: " << overdue
             << "\n  Shade places: " << site.totalCapacity() << " at " << site.restPointCount() << " rest points"
             << "  | Breaks logged: " << log.size() << "  | Midday break: "
             << (middayBreakNow() ? "IN FORCE NOW" : (inMiddayBreakSeason(month, day) ? "season (12:30-15:00)" : "not in season"))
             << "\n";
    }

    /* ------------- The main feature: plan the next break round ------------- */
    void planRound() {
        banner("1. PLAN THE NEXT BREAK ROUND  -  priority + rota (circular list) + BFS to shade");
        int limit = sunLimit(tempC);
        bool ban = middayBreakNow();
        cout << "  " << dateText() << "  " << timeText(clock) << "  |  " << tempC << " C -> " << bandName(tempC)
             << ": a break is due after " << limit << " min in the sun\n";

        vector<Worker*> all;
        workers.forEach([&](Worker& w) { all.push_back(&w); });
        if (all.empty()) { cout << "  No workers registered.\n"; pauseScreen(); return; }

        struct Pick { Worker* w; string reason; int rest = -1; int hops = -1; string route; };
        vector<Pick> picks;
        unordered_set<int> picked;

        if (ban) {
            cout << "\n  MIDDAY BREAK IN FORCE (15 Jun - 15 Sep, 12:30-15:00): all outdoor work stops.\n";
            vector<Worker*> v = all;
            rankByUrgency(v);                                     // most urgent get shade first
            for (Worker* w : v) { picks.push_back({w, "MIDDAY", -1, -1, ""}); picked.insert(w->id); }
        } else {
            // Rule 1 - PRIORITY: anyone at or past the heat limit rests now
            vector<Worker*> due;
            for (Worker* w : all) if (w->sinceRest >= limit) due.push_back(w);
            rankByUrgency(due);                                   // insertion sort, O(d^2)
            for (Worker* w : due) { picks.push_back({w, "PRIORITY", -1, -1, ""}); picked.insert(w->id); }
            cout << "\n  Rule 1 (priority): " << due.size() << " worker(s) at or past " << limit << " min in the sun.\n";

            // Rule 2 - ROTA: the circular list hands out a few extra breaks in turn
            int slots = ROTA_SLOTS, steps = 0, n = rota.size(), added = 0;
            while (slots > 0 && steps < n) {
                Worker* w = rota.front();
                rota.rotate();                                    // O(1): next person is now first
                ++steps;
                if (picked.count(w->id) || w->sinceRest == 0) continue;   // already chosen / just rested
                picks.push_back({w, "ROTA", -1, -1, ""});
                picked.insert(w->id);
                --slots;
                ++added;
            }
            cout << "  Rule 2 (rota):     " << added << " more worker(s) taken in turn from the circular rota.\n";
        }

        // Route every chosen worker to the nearest rest point that still has space (BFS)
        vector<int> freeCap = site.capacities();
        for (Pick& p : picks) {
            vector<int> dist, parent;
            vector<int> order = site.bfs(p.w->zone, dist, parent);
            for (int z : order) {
                if (site.isRest(z) && freeCap[z] > 0) {
                    --freeCap[z];
                    p.rest = z; p.hops = dist[z]; p.route = site.routeText(parent, z);
                    break;
                }
            }
        }

        cout << "\n  " << left << setw(4) << "#" << setw(6) << "ID" << setw(17) << "Name" << setw(17) << "Working in"
             << setw(6) << "Sun" << setw(7) << "Since" << setw(10) << "Reason" << "Send to (hops)\n  " << string(84, '-') << "\n";
        if (picks.empty()) cout << "  Nobody needs a break this round.\n";
        int placed = 0, unplaced = 0, longWalks = 0;
        for (size_t i = 0; i < picks.size(); ++i) {
            const Pick& p = picks[i];
            cout << "  " << setw(4) << i + 1 << setw(6) << p.w->id << setw(17) << cut(p.w->name, 16) << setw(17)
                 << cut(site.name(p.w->zone), 16) << setw(6) << p.w->sunMin << setw(7) << p.w->sinceRest << setw(10)
                 << p.reason;
            if (p.rest >= 0) { cout << site.name(p.rest) << " (" << p.hops << ")\n"; ++placed; if (p.hops > MAX_WALK_HOPS) ++longWalks; }
            else { cout << "NO SHADE SPACE\n"; ++unplaced; }
        }

        if (longWalks) {
            cout << "\n  Long walks to shade (more than " << MAX_WALK_HOPS << " links):\n";
            for (const Pick& p : picks)
                if (p.rest >= 0 && p.hops > MAX_WALK_HOPS) cout << "   " << p.w->name << ": " << p.route << "\n";
            cout << "  -> Shade gap. See menu 6 to add a shade point closer to these zones.\n";
        }

        // Apply the round: rested workers reset, everyone else gains 15 min in the sun
        ++roundNo;
        unordered_set<int> rested;
        for (const Pick& p : picks) {
            if (p.rest < 0) continue;
            BreakRecord r;
            r.round = roundNo; r.time = clock; r.workerId = p.w->id; r.workerName = p.w->name;
            r.restPoint = site.name(p.rest); r.reason = p.reason; r.hops = p.hops;
            r.prevSince = p.w->sinceRest; r.prevSun = p.w->sunMin;
            log.append(r);                                         // DLL append O(1)
            p.w->sinceRest = 0;
            ++p.w->breaks;
            rested.insert(p.w->id);
        }
        for (Worker* w : all)
            if (!rested.count(w->id)) { w->sunMin += ROUND_MIN; w->sinceRest += ROUND_MIN; }
        clock += ROUND_MIN;

        cout << "\n  ROUND " << roundNo << " DONE: " << placed << " resting in shade, "
             << static_cast<int>(all.size()) - placed << " still outdoors. Clock is now " << timeText(clock) << ".\n";
        if (unplaced) {
            cout << "  WARNING: " << unplaced << " worker(s) needed shade but every rest point was full.\n";
            if (ban)
                cout << "  Midday break needs " << all.size() << " shaded places; the site has " << site.totalCapacity()
                     << ". Short by " << static_cast<int>(all.size()) - site.totalCapacity()
                     << ". Employers must provide shaded rest areas.\n";
            cout << "  -> Add rest space in menu 6.\n";
        }
        pauseScreen();
    }

    /* ------------- Worker register (SLL) ------------- */
    void registerMenu() {
        while (true) {
            banner("2. WORKER REGISTER  -  Singly Linked List");
            cout << "  1. Display all workers\n  2. Register a new worker\n  3. Update a worker (name / crew / zone)\n"
                    "  4. Remove a worker\n  0. Back\n";
            int c = readInt("  Choice: ", 0, 4);
            if (c == 0) return;
            if (c == 1) {
                printWorkerHeader();
                workers.forEach([&](Worker& w) { printWorker(w, site); });
                cout << "  Total workers: " << workers.size() << "   [traversal head -> NULL, O(n)]\n";
            } else if (c == 2) {
                Worker w;
                w.id = readInt("  Worker ID (1-999999): ", 1, 999999);
                if (index.find(w.id)) { cout << "  ID " << w.id << " already exists (IDs must be unique).\n"; pauseScreen(); continue; }
                w.name = readNonEmpty("  Full name: ");
                w.crew = readCrew("  Crew letter: ");
                w.zone = askZone("  Working zone: ");
                addWorker(w);
                cout << "  Registered. SLL append O(1) + BST insert O(log n) + added to the rota ring O(1).\n";
            } else if (c == 3) {
                Worker* w = askWorker("  Worker ID to update: ");
                if (w) {
                    printWorkerHeader(); printWorker(*w, site);
                    cout << "  Field: 1.Name 2.Crew 3.Working zone\n";
                    int f = readInt("  Choice: ", 1, 3);
                    if (f == 1) w->name = readNonEmpty("  New name: ");
                    else if (f == 2) w->crew = readCrew("  New crew letter: ");
                    else w->zone = askZone("  New zone: ");
                    cout << "  Updated in place (found via BST, no node moved).\n";
                }
            } else {
                Worker* w = askWorker("  Worker ID to remove: ");
                if (w) {
                    int id = w->id;
                    rota.remove(id);            // remove every pointer first ...
                    index.remove(id);
                    workers.remove(id);         // ... then free the list node
                    cout << "  Removed worker " << id << " (from the rota ring, the BST and the list).\n";
                }
            }
            pauseScreen();
        }
    }

    /* ------------- Search (CLO3) ------------- */
    void searchMenu() {
        while (true) {
            banner("3. SEARCH WORKERS  -  Linear vs Binary vs BST");
            cout << "  1. Linear search: everyone in a crew\n  2. Linear search: name keyword\n"
                    "  3. Binary search by worker ID (sorted array copy)\n"
                    "  4. Head-to-head for one ID: linear vs binary vs BST\n  0. Back\n";
            int c = readInt("  Choice: ", 0, 4);
            if (c == 0) return;
            long long comps = 0;
            if (c == 1 || c == 2) {
                vector<Worker*> hits = (c == 1) ? workers.linearFindCrew(readCrew("  Crew letter: "), comps)
                                                : workers.linearFindName(readNonEmpty("  Name keyword: "), comps);
                if (hits.empty()) cout << "  No match.\n";
                else { printWorkerHeader(); for (Worker* w : hits) printWorker(*w, site); }
                cout << "  Linear search examined all " << comps << " workers -> O(n)\n"
                        "  (Binary search cannot do this: many workers share a crew, and keywords\n"
                        "   have no single sorted position.)\n";
            } else if (c == 3) {
                vector<Worker> arr = workers.toArray();
                Metrics prep;
                insertionSort(arr, SortKey::ID, prep);
                int pos = binarySearchId(arr, readInt("  Worker ID: ", 1, 999999), comps);
                if (pos >= 0) { printWorkerHeader(); printWorker(arr[pos], site); } else cout << "  Not found.\n";
                cout << "  Binary search comparisons: " << comps << "  (log2(" << arr.size() << ") ~ " << fixed
                     << setprecision(2) << log2(max<size_t>(arr.size(), 1)) << ")\n  Note: the copy had to be sorted first ("
                     << prep.comparisons << " comparisons). Binary search pays off when\n"
                        "  the data stays sorted and is searched many times.\n";
            } else {
                int id = readInt("  Worker ID: ", 1, 999999);
                long long lin = 0, bin = 0;
                workers.linearFindId(id, lin);
                vector<Worker> arr = workers.toArray();
                Metrics prep;
                insertionSort(arr, SortKey::ID, prep);
                binarySearchId(arr, id, bin);
                vector<int> path;
                Worker* w = index.search(id, path);
                cout << "  " << left << setw(28) << "Method" << "Comparisons\n  " << string(40, '-') << "\n"
                     << "  " << setw(28) << "Linear (linked list)" << lin << "\n"
                     << "  " << setw(28) << "Binary (sorted array)" << bin << "\n"
                     << "  " << setw(28) << "BST (tree index)" << path.size() << "\n"
                     << "  Result: " << (w ? w->name : string("not found")) << "\n";
            }
            pauseScreen();
        }
    }

    /* ------------- Sort (CLO3) ------------- */
    void sortMenu() {
        banner("4. SORT / RANK WORKERS  -  Bubble vs Insertion");
        cout << "  Sort by: 1. Worker ID   2. Name   3. Most sun exposure today (heat report)\n";
        int k = readInt("  Choice: ", 1, 3);
        SortKey key = k == 1 ? SortKey::ID : (k == 2 ? SortKey::NAME : SortKey::SUN);
        vector<Worker> a = workers.toArray(), b = a;
        Metrics mb, mi;
        bubbleSort(a, key, mb);
        insertionSort(b, key, mi);
        cout << "\n  Sorted by " << keyName(key) << ":\n";
        printWorkerHeader();
        for (const Worker& w : b) printWorker(w, site);
        cout << "\n  " << left << setw(18) << "Algorithm" << setw(14) << "Comparisons" << setw(16) << "Swaps/Shifts"
             << "Time (ms)\n  " << string(58, '-') << "\n"
             << "  " << setw(18) << "Bubble sort" << setw(14) << mb.comparisons << setw(16) << mb.moves << fixed
             << setprecision(4) << mb.ms << "\n"
             << "  " << setw(18) << "Insertion sort" << setw(14) << mi.comparisons << setw(16) << mi.moves << mi.ms << "\n"
             << "  (n = " << a.size() << ". Run the Performance Lab for large-n comparisons.)\n";
        if (readYesNo("\n  Apply this order to the worker register")) {
            vector<int> ids;
            for (const Worker& w : b) ids.push_back(w.id);
            workers.relinkInOrder(ids);
            cout << "  Register nodes re-linked (no worker data was copied or moved).\n";
        }
        pauseScreen();
    }

    /* ------------- Rota + break log (CLL + DLL) ------------- */
    void logMenu() {
        while (true) {
            banner("5. BREAK ROTA & BREAK LOG  -  Circular LL + Doubly LL");
            cout << "  1. Show the break rota (circular list)\n  2. Log oldest -> newest\n  3. Log newest -> oldest\n"
                    "  4. One worker's breaks (walk backwards)\n  5. Browse the log with a cursor (prev/next)\n"
                    "  6. Undo the latest break record\n  0. Back\n";
            int c = readInt("  Choice: ", 0, 6);
            if (c == 0) return;
            if (c == 1) rota.display();
            else if (c == 2) log.showForward();
            else if (c == 3) log.showBackward();
            else if (c == 4) { Worker* w = askWorker("  Worker ID: "); if (w) log.showForWorker(w->id); }
            else if (c == 5) log.browse();
            else {
                const BreakRecord* r = log.last();
                if (!r) cout << "  Nothing to undo.\n";
                else if (r->round != roundNo) cout << "  Only breaks from the latest round can be undone.\n";
                else {
                    Worker* w = index.find(r->workerId);
                    if (!w) cout << "  Cannot undo: worker " << r->workerId << " is no longer registered.\n";
                    else if (w->sinceRest != 0) cout << "  Cannot undo safely: the worker's record has changed since.\n";
                    else {
                        w->sinceRest = r->prevSince + ROUND_MIN;   // they worked that round instead
                        w->sunMin = r->prevSun + ROUND_MIN;
                        --w->breaks;
                        cout << "  Undid break #" << r->no << " (" << r->workerName << "). Exposure restored: "
                             << w->sinceRest << " min since rest.\n";
                        log.popLast();                             // O(1)
                    }
                }
            }
            pauseScreen();
        }
    }

    /* ------------- Site map (graph) ------------- */
    void siteMenu() {
        while (true) {
            banner("6. SITE MAP & SHADE COVERAGE  -  Graph (adjacency list), BFS, DFS");
            cout << "  1. Show the site map (adjacency list)\n  2. Shade coverage: find shade gaps (multi-source BFS)\n"
                    "  3. Route from a zone to the nearest shade (BFS)\n  4. Cut-off check after closing paths (DFS)\n"
                    "  5. Close a path (crane lift, excavation, ...)\n  6. Reopen a closed path\n"
                    "  7. Add or resize a rest point (put up a shade tent)\n  0. Back\n";
            int c = readInt("  Choice: ", 0, 7);
            if (c == 0) return;
            if (c == 1) site.display(workersPerZone());
            else if (c == 2) {
                vector<int> nearest;
                vector<int> dist = site.distToShade(nearest);
                vector<int> per = workersPerZone();
                cout << "  " << left << setw(18) << "Zone" << setw(9) << "Workers" << setw(17) << "Nearest shade" << setw(6)
                     << "Hops" << "Status\n  " << string(64, '-') << "\n";
                int gaps = 0, gapWorkers = 0;
                for (int z = 0; z < site.size(); ++z) {
                    string status = dist[z] < 0 ? "CUT OFF" : (dist[z] > MAX_WALK_HOPS ? "SHADE GAP" : "ok");
                    if (status != "ok") { ++gaps; gapWorkers += per[z]; }
                    cout << "  " << setw(18) << cut(site.name(z), 17) << setw(9) << per[z] << setw(17)
                         << (nearest[z] < 0 ? "-" : cut(site.name(nearest[z]), 16)) << setw(6)
                         << (dist[z] < 0 ? "-" : to_string(dist[z])) << status << "\n";
                }
                cout << "  " << gaps << " zone(s) more than " << MAX_WALK_HOPS << " links from shade, with " << gapWorkers
                     << " worker(s) in them.\n  (Multi-source BFS: every rest point starts in the queue at distance 0.)\n";
            } else if (c == 3) {
                int s = askZone("  From zone: ");
                vector<int> dist, parent;
                vector<int> order = site.bfs(s, dist, parent);
                int best = -1;
                for (int z : order) if (site.isRest(z)) { best = z; break; }
                cout << "  BFS levels from " << site.name(s) << ":";
                int lvl = -1;
                for (int u : order) {
                    if (dist[u] != lvl) { lvl = dist[u]; cout << "\n   " << lvl << " link" << (lvl == 1 ? " " : "s") << ": "; }
                    else cout << ", ";
                    cout << site.name(u);
                }
                cout << "\n";
                if (best < 0) cout << "  No rest point can be reached from here!\n";
                else cout << "  Nearest shade: " << site.name(best) << " (" << dist[best] << " links)\n  Route: "
                          << site.routeText(parent, best) << "\n";
            } else if (c == 4) {
                vector<int> comp;
                int k = site.components(comp);
                vector<bool> compHasShade(k, false);
                for (int z = 0; z < site.size(); ++z) if (site.isRest(z)) compHasShade[comp[z]] = true;
                vector<int> per = workersPerZone();
                cout << "  Connected components (DFS): " << k << "\n";
                int cutZones = 0, cutWorkers = 0;
                for (int ci = 0; ci < k; ++ci) {
                    cout << "   Part " << ci + 1 << (compHasShade[ci] ? " (has shade): " : " (NO SHADE): ");
                    bool first = true;
                    for (int z = 0; z < site.size(); ++z)
                        if (comp[z] == ci) {
                            cout << (first ? "" : ", ") << site.name(z);
                            first = false;
                            if (!compHasShade[ci]) { ++cutZones; cutWorkers += per[z]; }
                        }
                    cout << "\n";
                }
                if (cutZones) cout << "  CUT OFF FROM SHADE: " << cutZones << " zone(s), " << cutWorkers
                                   << " worker(s). Reopen a path or add a shade tent there.\n";
                else cout << "  Every zone can still reach a rest point.\n";
            } else if (c == 5) {
                int u = askZone("  Path from zone: ");
                int v = readInt("  to zone: ", 1, site.size()) - 1;
                if (site.closePath(u, v)) { closedPaths.push_back({u, v}); cout << "  Closed " << site.name(u) << " - " << site.name(v) << ".\n"; }
                else cout << "  There is no open path between those zones.\n";
            } else if (c == 6) {
                if (closedPaths.empty()) cout << "  No closed paths.\n";
                else {
                    for (size_t i = 0; i < closedPaths.size(); ++i)
                        cout << "  " << i + 1 << ". " << site.name(closedPaths[i].first) << " - " << site.name(closedPaths[i].second) << "\n";
                    int k = readInt("  Reopen which: ", 1, static_cast<int>(closedPaths.size())) - 1;
                    site.addPath(closedPaths[k].first, closedPaths[k].second);
                    closedPaths.erase(closedPaths.begin() + k);
                    cout << "  Path reopened.\n";
                }
            } else {
                int z = askZone("  Zone for the rest point: ");
                int capNew = readInt("  Places (0 removes it, max 50): ", 0, 50);
                site.setRestPoint(z, capNew);
                cout << "  " << site.name(z) << " now has " << capNew << " shaded places. Site total: "
                     << site.totalCapacity() << ".\n";
            }
            pauseScreen();
        }
    }

    /* ------------- Settings ------------- */
    void settingsMenu() {
        banner("7. DATE, TIME AND TEMPERATURE");
        cout << "  1. Set the date\n  2. Set the time\n  3. Set the temperature\n  4. Start a new day (07:00, exposure reset)\n  0. Back\n";
        int c = readInt("  Choice: ", 0, 4);
        if (c == 1) { month = readInt("  Month (1-12): ", 1, 12); day = readInt("  Day (1-31): ", 1, 31); }
        else if (c == 2) { int h = readInt("  Hour (0-23): ", 0, 23); clock = h * 60 + readInt("  Minute (0-59): ", 0, 59); }
        else if (c == 3) tempC = readInt("  Temperature in C (20-55): ", 20, 55);
        else if (c == 4) {
            clock = 7 * 60;
            workers.forEach([](Worker& w) { w.sunMin = 0; w.sinceRest = 0; w.breaks = 0; });
            cout << "  New day started at 07:00. Exposure reset for every worker.\n";
        }
        if (c) { cout << "  Saved.\n"; pauseScreen(); }
    }

    /* ------------- BST (CLO5) ------------- */
    void bstMenu() {
        while (true) {
            banner("8. WORKER ID INDEX  -  Binary Search Tree");
            cout << "  1. Search by ID (shows the path taken)\n  2. In-order traversal (sorted IDs)\n"
                    "  3. Draw the tree\n  4. Tree statistics\n  0. Back\n";
            int c = readInt("  Choice: ", 0, 4);
            if (c == 0) return;
            if (c == 1) {
                int id = readInt("  Worker ID: ", 1, 999999);
                vector<int> path;
                Worker* w = index.search(id, path);
                cout << "  Path: ";
                for (size_t i = 0; i < path.size(); ++i) {
                    if (i) cout << " -> ";
                    cout << path[i];
                    if (i + 1 < path.size()) cout << (id < path[i] ? " (left)" : " (right)");
                }
                cout << "\n  " << (w ? "FOUND: " + w->name + " (crew " + string(1, w->crew) + ")" : string("NOT FOUND (reached a null link)"))
                     << "\n  Comparisons: " << path.size() << " (tree height " << index.height() << ")\n";
            } else if (c == 2) {
                printWorkerHeader();
                for (Worker* w : index.inorderList()) printWorker(*w, site);
                cout << "  In-order traversal (Left, Node, Right) always yields ascending IDs.\n";
            } else if (c == 3) index.draw();
            else {
                int n = index.size(), h = index.height();
                cout << "  Nodes: " << n << "\n  Height: " << h << "\n  Ideal (balanced) height: "
                     << (n ? static_cast<int>(floor(log2(n))) + 1 : 0) << "\n  Worst case (IDs inserted in order): " << n
                     << "\n  Inserting IDs in sorted order would turn the tree into a chain and\n"
                        "  search would degrade to O(n). An AVL tree would prevent this.\n";
            }
            pauseScreen();
        }
    }

    /* ------------- Performance lab (CLO2 + CLO3) ------------- */
    static vector<Worker> randomWorkers(int n, mt19937& rng) {
        vector<int> ids(n);
        iota(ids.begin(), ids.end(), 10000);
        shuffle(ids.begin(), ids.end(), rng);
        uniform_int_distribution<int> sun(0, 300), letter(0, 25);
        vector<Worker> v(n);
        for (int i = 0; i < n; ++i) {
            v[i].id = ids[i];
            v[i].sunMin = sun(rng);
            v[i].name = "Worker ";
            for (int j = 0; j < 5; ++j) v[i].name += static_cast<char>('A' + letter(rng));
        }
        return v;
    }

    static void sortTrial(const string& label, const vector<Worker>& base) {
        vector<Worker> a = base, b = base;
        Metrics mb, mi;
        bubbleSort(a, SortKey::ID, mb);
        insertionSort(b, SortKey::ID, mi);
        cout << "  " << left << setw(16) << label << setw(12) << "Bubble" << setw(14) << mb.comparisons << setw(14)
             << mb.moves << fixed << setprecision(3) << mb.ms << "\n"
             << "  " << setw(16) << "" << setw(12) << "Insertion" << setw(14) << mi.comparisons << setw(14) << mi.moves
             << mi.ms << "\n";
    }

    static void performanceLab() {
        banner("9. PERFORMANCE LAB  -  measured vs theoretical complexity");
        int n = readInt("  Number of synthetic workers n (100-5000, try 2000): ", 100, 5000);
        mt19937 rng(2026);                                   // fixed seed -> reproducible
        vector<Worker> randomV = randomWorkers(n, rng);
        vector<Worker> sortedV = randomV;
        sort(sortedV.begin(), sortedV.end(), [](const Worker& x, const Worker& y) { return x.id < y.id; });
        vector<Worker> reversedV(sortedV.rbegin(), sortedV.rend());

        cout << "\n  SORTING (key = worker ID)\n  " << left << setw(16) << "Input" << setw(12) << "Algorithm" << setw(14)
             << "Comparisons" << setw(14) << "Swaps/Shifts" << "Time (ms)\n  " << string(66, '-') << "\n";
        sortTrial("Random", randomV);
        sortTrial("Already sorted", sortedV);
        sortTrial("Reverse sorted", reversedV);
        double nn = static_cast<double>(n);
        cout << "  Theory: n(n-1)/2 = " << static_cast<long long>(nn * (nn - 1) / 2)
             << " comparisons in the worst case; n-1 = " << n - 1 << " in the best case.\n";

        const int Q = 1000;
        uniform_int_distribution<int> pick(0, n - 1);
        vector<int> keys(Q);
        for (int i = 0; i < Q; ++i) keys[i] = (i % 2 == 0) ? sortedV[pick(rng)].id : 1 + pick(rng);   // half miss
        long long linC = 0, binC = 0;
        int found = 0;
        auto t0 = Clock::now();
        for (int k : keys) found += linearSearchId(sortedV, k, linC) >= 0;
        double linMs = msSince(t0);
        t0 = Clock::now();
        for (int k : keys) found += binarySearchId(sortedV, k, binC) >= 0;
        double binMs = msSince(t0);

        cout << "\n  SEARCHING (" << Q << " lookups, half present / half absent)\n  " << left << setw(16) << "Method"
             << setw(20) << "Avg comparisons" << setw(16) << "Total ms" << "Theory\n  " << string(66, '-') << "\n"
             << "  " << setw(16) << "Linear" << setw(20) << fixed << setprecision(1) << double(linC) / Q << setw(16)
             << setprecision(3) << linMs << "O(n): ~" << (3 * n) / 4 << " avg here\n"
             << "  " << setw(16) << "Binary" << setw(20) << setprecision(1) << double(binC) / Q << setw(16)
             << setprecision(3) << binMs << "O(log n): log2(n) = " << setprecision(1) << log2(nn) << "\n"
             << "  Binary search was about " << setprecision(0) << double(linC) / max(1LL, binC)
             << "x fewer comparisons. (" << found << " hits found in total.)\n";
        pauseScreen();
    }

    /* ------------- CLO2 cheat-sheet ------------- */
    static void complexitySheet() {
        banner("10. BIG-O CHEAT-SHEET  -  operations used in Smart Heat Management System");
        struct Row { const char* op; const char* ds; const char* best; const char* avg; const char* worst; const char* space; };
        const Row rows[] = {
            {"Register worker (append)", "Singly LL",    "O(1)",   "O(1)",     "O(1)",     "O(1)"},
            {"Remove worker",            "Singly LL",    "O(1)",   "O(n)",     "O(n)",     "O(1)"},
            {"Linear search",            "LL / array",   "O(1)",   "O(n)",     "O(n)",     "O(1)"},
            {"Binary search",            "Sorted array", "O(1)",   "O(log n)", "O(log n)", "O(1)"},
            {"Bubble sort",              "Array",        "O(n)",   "O(n^2)",   "O(n^2)",   "O(1)"},
            {"Insertion sort",           "Array",        "O(n)",   "O(n^2)",   "O(n^2)",   "O(1)"},
            {"Log / undo a break",       "Doubly LL",    "O(1)",   "O(1)",     "O(1)",     "O(1)"},
            {"Rota: front / rotate",     "Circular LL",  "O(1)",   "O(1)",     "O(1)",     "O(1)"},
            {"BST insert / search",      "BST",          "O(1)",   "O(log n)", "O(n)",     "O(1)*"},
            {"BST in-order traversal",   "BST",          "O(n)",   "O(n)",     "O(n)",     "O(h)"},
            {"BFS / DFS / multi-BFS",    "Graph (adj)",  "O(V+E)", "O(V+E)",   "O(V+E)",   "O(V)"},
            {"Plan a break round",       "All combined", "-",      "see note", "see note", "O(n+V)"},
        };
        cout << "  " << left << setw(26) << "Operation" << setw(14) << "Structure" << setw(9) << "Best" << setw(11)
             << "Average" << setw(11) << "Worst" << "Space\n  " << string(78, '-') << "\n";
        for (const Row& r : rows)
            cout << "  " << setw(26) << r.op << setw(14) << r.ds << setw(9) << r.best << setw(11) << r.avg << setw(11)
                 << r.worst << r.space << "\n";
        cout << "  * iterative version. n = workers, h = tree height, V = zones, E = paths.\n"
                "  Plan a break round: O(n) scan + O(d^2) insertion sort of the d workers due\n"
                "  + O(n) rota steps at most + one BFS O(V+E) for each of the k workers sent\n"
                "  to rest = O(n + d^2 + k(V+E)). The site map is small, so this is fast.\n";
        pauseScreen();
    }

    /* ------------- CLO1 justification ------------- */
    void whyLinkedLists() {
        banner("11. WHY LINKED LISTS AND NOT A STATIC ARRAY?  (CLO1)");
        int n = workers.size();
        cout << "  Live example with the current register (n = " << n << "):\n\n  " << left << setw(36) << "Task"
             << setw(20) << "Static array" << "Linked list\n  " << string(72, '-') << "\n"
             << "  " << setw(36) << "Add a worker at the front" << setw(20) << (to_string(n) + " shifts") << "1 pointer change\n"
             << "  " << setw(36) << "Remove the first worker" << setw(20) << (to_string(n > 0 ? n - 1 : 0) + " shifts") << "1 pointer change\n"
             << "  " << setw(36) << "Worker 201 joins (capacity 200)" << setw(20) << "Fails / resize" << "Always works\n"
             << "  " << setw(36) << ("Memory for " + to_string(n) + " workers, cap 200") << setw(20) << "200 slots" << (to_string(n) + " nodes\n")
             << "  " << setw(36) << "Access the i-th worker" << setw(20) << "O(1)" << "O(n)  <- trade-off\n"
             << "  " << setw(36) << "Rota: move to the next person" << setw(20) << "Index wrap maths" << "Circular: rotate O(1)\n"
             << "  " << setw(36) << "Undo the last break" << setw(20) << "Shift / search" << "Doubly: O(1)\n\n"
             << "  Real-world analogy: an array is a fixed row of hard hats on a shelf - when\n"
             << "  someone leaves, everyone shuffles along; when the shelf is full, nobody new\n"
             << "  fits. A linked list is a chain of name tags, each pointing to the next.\n"
             << "  This system covers the weakness (slow i-th access) with a BST for ID lookup.\n";
        pauseScreen();
    }
};

/* =====================================================================
 *  SECTION 10 - main(): the interactive menu loop
 * ===================================================================== */

int main() {
    SmartHeatSystem app;
    app.seed();

    while (true) {
        banner("SMART HEAT MANAGEMENT SYSTEM  (DBTE 7544 CA4)");
        app.dashboard();
        cout << string(78, '-') << "\n"
             << "   1. PLAN THE NEXT BREAK ROUND (15 min)          [Priority + Circular rota + BFS]\n"
             << "   2. Worker register: add / update / remove      [Singly Linked List]\n"
             << "   3. Search workers                              [Linear & Binary search]\n"
             << "   4. Sort / rank workers (heat report)           [Bubble & Insertion sort]\n"
             << "   5. Break rota and break log (undo)             [Circular + Doubly LL]\n"
             << "   6. Site map, shade gaps, closed paths          [Graph: BFS & DFS]\n"
             << "   7. Date, time and temperature                  [Settings]\n"
             << "   8. Worker ID index                             [Binary Search Tree]\n"
             << "   9. Performance lab                             [Measured Big-O]\n"
             << "  10. Big-O cheat-sheet                           [Complexity table]\n"
             << "  11. Why linked lists, not arrays?               [CLO1]\n"
             << "   0. Exit\n";
        int c = readInt("  Choose an option: ", 0, 11);
        switch (c) {
            case 1:  app.planRound(); break;
            case 2:  app.registerMenu(); break;
            case 3:  app.searchMenu(); break;
            case 4:  app.sortMenu(); break;
            case 5:  app.logMenu(); break;
            case 6:  app.siteMenu(); break;
            case 7:  app.settingsMenu(); break;
            case 8:  app.bstMenu(); break;
            case 9:  SmartHeatSystem::performanceLab(); break;
            case 10: SmartHeatSystem::complexitySheet(); break;
            case 11: app.whyLinkedLists(); break;
            case 0:  cout << "  Stay cool. Goodbye from Smart Heat Management System!\n"; return 0;
        }
    }
}
