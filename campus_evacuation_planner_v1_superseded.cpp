// =====================================================================================
//  CS221 Data Structures & Algorithms - Term Project
//  Campus Emergency Evacuation & Rescue Resource Planner
//
//  Single-file C++ (C++11). Compile:  g++ -std=c++11 -O2 -Wall -Wextra campus_evacuation_planner.cpp -o planner
//
//  Student-implemented data structures (no STL containers / no std::sort):
//    - Adjacency-matrix graph ........ CampusGraph
//    - Queue (linked list) ........... IntQueue        -> BFS
//    - Stack (array) ................. IntStack        -> route reconstruction
//    - Stack (linked list) ........... UndoStack       -> undo of road / shelter-capacity updates
//    - Singly linked lists ........... IncidentList, AllocationList, EventLog
//    - AVL tree ...................... IncidentAVL     -> index of incidents by ID
//    - Binary max heap ............... IncidentMaxHeap -> priority queue of waiting incidents
//    - Sorting ....................... insertionSort(), mergeSort()
//    - Searching ..................... AVL search, binary search (resources), linear search (names)
// =====================================================================================

#include <iostream>
#include <iomanip>
#include <string>
#include <cstdlib>
#include <chrono>

using namespace std;

// =====================================================================================
// SECTION 1: CONSTANTS, ENUMS AND NAME TABLES
// =====================================================================================

const int MAX_NODES = 400;          // maximum locations in a graph (campus uses 26)
const int MAX_SHELTERS = 10;
const int MAX_RESOURCES = 20;
const int MAX_HEAP_SIZE = 20000;
const int INF = 1000000000;         // "infinite" distance

const int CONGESTION_PENALTY_PERCENT = 50;  // congested link costs +50 %
const int TYPE_MISMATCH_PENALTY = 15;       // extra score if resource type is not ideal
const int MAX_SEVERITY = 5;
const int MAX_POPULATION = 10000;
const int MAX_SHELTER_CAPACITY = 10000;

enum LocationType   { BUILDING, GATE, JUNCTION, SHELTER_POINT };
enum RoadStatus     { OPEN, CONGESTED, BLOCKED, HAZARDOUS };
enum SafetyStatus   { SAFE, UNSAFE };
enum IncidentType   { FIRE, GAS_LEAK, STRUCTURAL, MEDICAL, TRAPPED, FLOOD, CHEMICAL, OTHER_INCIDENT };
enum IncidentStatus { WAITING, DISPATCHED, COMPLETED, CANCELLED };
enum ResourceType   { FIRE_TRUCK, AMBULANCE, RESCUE_TEAM, HAZMAT_UNIT, SECURITY_TEAM };
enum ResourceStatus { AVAILABLE, BUSY };
enum UndoType       { UNDO_ROAD_STATUS, UNDO_SHELTER_CAPACITY };

const int NUM_ROAD_STATUSES = 4;
const int NUM_INCIDENT_TYPES = 8;

const string LOCATION_TYPE_NAMES[]   = { "BUILDING", "GATE", "ROAD/CORRIDOR", "SHELTER" };
const string ROAD_STATUS_NAMES[]     = { "OPEN", "CONGESTED", "BLOCKED", "HAZARDOUS" };
const string SAFETY_NAMES[]          = { "SAFE", "UNSAFE" };
const string INCIDENT_TYPE_NAMES[]   = { "Fire", "Gas leak", "Structural damage", "Medical emergency",
                                         "Trapped persons", "Flooding", "Chemical spill", "Other" };
const string INCIDENT_STATUS_NAMES[] = { "WAITING", "DISPATCHED", "COMPLETED", "CANCELLED" };
const string RESOURCE_TYPE_NAMES[]   = { "Fire truck", "Ambulance", "Rescue team", "Hazmat unit", "Security team" };
const string RESOURCE_STATUS_NAMES[] = { "AVAILABLE", "BUSY" };

// Which resource type is best suited for each incident type (index = IncidentType)
const int PREFERRED_RESOURCE[] = { FIRE_TRUCK, HAZMAT_UNIT, RESCUE_TEAM, AMBULANCE,
                                   RESCUE_TEAM, RESCUE_TEAM, HAZMAT_UNIT, SECURITY_TEAM };

// =====================================================================================
// SECTION 2: ENTITY STRUCTURES
// =====================================================================================

struct Location {
    int id;
    string name;
    int type;                 // LocationType
    int population;           // people inside at the start (buildings only)
    int waiting;              // people still needing a shelter
    string unservedReason;    // why people are still waiting (filled by allocation)
};

struct Edge {
    bool exists;
    int distance;             // base travel cost
    int capacity;             // people the link can carry in one evacuation wave
    int status;               // RoadStatus
    int load;                 // people currently routed over this link
};

struct Shelter {
    int id;
    string name;
    int locationId;
    int capacity;
    int occupancy;
    int initialOccupancy;     // people already there when the dataset was loaded
    int safety;               // SafetyStatus
};

struct Incident {
    int id;
    int type;                 // IncidentType
    int severity;             // 1 (minor) .. 5 (life threatening)
    int population;           // affected people
    int timeReceived;         // simulation minute
    int locationId;
    int status;               // IncidentStatus
    int priority;             // computed by computePriority()
    int assignedResourceId;   // -1 if none
};

struct Resource {
    int id;
    string name;
    int type;                 // ResourceType
    int locationId;
    int status;               // ResourceStatus
    int assignedIncidentId;   // -1 if none
    int travelCost;           // travel cost to the assigned incident
};

struct Allocation {
    int id;
    int buildingId;
    int shelterIndex;         // index in shelters[] array
    int people;
    int routeCost;
    int path[MAX_NODES];      // route from building to shelter
    int pathLength;
};

// =====================================================================================
// SECTION 3: QUEUE (LINKED LIST)  - used by BFS
// =====================================================================================

struct QueueNode {
    int value;
    QueueNode* next;
};

class IntQueue {
private:
    QueueNode* front;
    QueueNode* rear;
    int count;

public:
    IntQueue() : front(nullptr), rear(nullptr), count(0) {}
    ~IntQueue() { clear(); }

    bool isEmpty() const { return front == nullptr; }
    int size() const { return count; }

    void enqueue(int value) {
        QueueNode* node = new QueueNode;
        node->value = value;
        node->next = nullptr;
        if (rear == nullptr) {
            front = rear = node;
        } else {
            rear->next = node;
            rear = node;
        }
        count++;
    }

    int dequeue() {                       // returns -1 if empty
        if (isEmpty()) return -1;
        QueueNode* oldFront = front;
        int value = oldFront->value;
        front = front->next;
        if (front == nullptr) rear = nullptr;
        delete oldFront;
        count--;
        return value;
    }

    void clear() {
        while (!isEmpty()) dequeue();
    }
};

// =====================================================================================
// SECTION 4: STACKS
//   IntStack  (array)        - route reconstruction
//   UndoStack (linked list)  - undo of supported updates
// =====================================================================================

class IntStack {
private:
    int data[MAX_NODES];
    int topIndex;

public:
    IntStack() : topIndex(-1) {}

    bool isEmpty() const { return topIndex == -1; }
    bool isFull() const { return topIndex == MAX_NODES - 1; }

    bool push(int value) {
        if (isFull()) return false;
        topIndex++;
        data[topIndex] = value;
        return true;
    }

    int pop() {                           // returns -1 if empty
        if (isEmpty()) return -1;
        int value = data[topIndex];
        topIndex--;
        return value;
    }
};

struct UndoAction {
    int type;          // UndoType
    int a;             // road: first endpoint   | capacity: shelter ID
    int b;             // road: second endpoint  | capacity: unused
    int oldValue;
    int newValue;
    string description;
};

struct UndoNode {
    UndoAction action;
    UndoNode* next;
};

class UndoStack {
private:
    UndoNode* top;
    int count;

public:
    UndoStack() : top(nullptr), count(0) {}
    ~UndoStack() { clear(); }

    bool isEmpty() const { return top == nullptr; }
    int size() const { return count; }

    void push(const UndoAction& action) {
        UndoNode* node = new UndoNode;
        node->action = action;
        node->next = top;
        top = node;
        count++;
    }

    bool peek(UndoAction& action) const {
        if (isEmpty()) return false;
        action = top->action;
        return true;
    }

    bool pop(UndoAction& action) {
        if (isEmpty()) return false;
        UndoNode* oldTop = top;
        action = oldTop->action;
        top = top->next;
        delete oldTop;
        count--;
        return true;
    }

    void print() const {
        if (isEmpty()) {
            cout << "  (undo stack is empty)\n";
            return;
        }
        cout << "  Undo stack (top first):\n";
        int position = 1;
        for (UndoNode* current = top; current != nullptr; current = current->next) {
            cout << "   " << position << ". " << current->action.description << "\n";
            position++;
        }
    }

    void clear() {
        UndoAction dummy;
        while (!isEmpty()) pop(dummy);
    }
};

// =====================================================================================
// SECTION 5: LINKED LISTS
//   IncidentList   - owns every incident record
//   AllocationList - evacuation assignments (building -> shelter)
//   EventLog       - history of executed operations
// =====================================================================================

struct IncidentNode {
    Incident data;
    IncidentNode* next;
};

class IncidentList {
private:
    IncidentNode* head;
    IncidentNode* tail;
    int count;

public:
    IncidentList() : head(nullptr), tail(nullptr), count(0) {}
    ~IncidentList() { clear(); }

    int size() const { return count; }
    IncidentNode* getHead() const { return head; }

    // Insert at end (O(1) thanks to the tail pointer). Returns address of the stored record.
    Incident* insertAtEnd(const Incident& incident) {
        IncidentNode* node = new IncidentNode;
        node->data = incident;
        node->next = nullptr;
        if (head == nullptr) {
            head = tail = node;
        } else {
            tail->next = node;
            tail = node;
        }
        count++;
        return &node->data;
    }

    Incident* findById(int id) const {        // linear search O(n)
        for (IncidentNode* current = head; current != nullptr; current = current->next) {
            if (current->data.id == id) return &current->data;
        }
        return nullptr;
    }

    bool removeById(int id) {
        IncidentNode* previous = nullptr;
        IncidentNode* current = head;
        while (current != nullptr && current->data.id != id) {
            previous = current;
            current = current->next;
        }
        if (current == nullptr) return false;
        if (previous == nullptr) head = current->next;
        else previous->next = current->next;
        if (current == tail) tail = previous;
        delete current;
        count--;
        return true;
    }

    void clear() {
        while (head != nullptr) {
            IncidentNode* next = head->next;
            delete head;
            head = next;
        }
        tail = nullptr;
        count = 0;
    }
};

struct AllocationNode {
    Allocation data;
    AllocationNode* next;
};

class AllocationList {
private:
    AllocationNode* head;
    AllocationNode* tail;
    int count;

public:
    AllocationList() : head(nullptr), tail(nullptr), count(0) {}
    ~AllocationList() { clear(); }

    int size() const { return count; }
    AllocationNode* getHead() const { return head; }

    Allocation* insertAtEnd(const Allocation& allocation) {
        AllocationNode* node = new AllocationNode;
        node->data = allocation;
        node->next = nullptr;
        if (head == nullptr) {
            head = tail = node;
        } else {
            tail->next = node;
            tail = node;
        }
        count++;
        return &node->data;
    }

    Allocation* findById(int id) const {
        for (AllocationNode* current = head; current != nullptr; current = current->next) {
            if (current->data.id == id) return &current->data;
        }
        return nullptr;
    }

    bool removeById(int id) {
        AllocationNode* previous = nullptr;
        AllocationNode* current = head;
        while (current != nullptr && current->data.id != id) {
            previous = current;
            current = current->next;
        }
        if (current == nullptr) return false;
        if (previous == nullptr) head = current->next;
        else previous->next = current->next;
        if (current == tail) tail = previous;
        delete current;
        count--;
        return true;
    }

    void clear() {
        while (head != nullptr) {
            AllocationNode* next = head->next;
            delete head;
            head = next;
        }
        tail = nullptr;
        count = 0;
    }
};

struct EventNode {
    int time;
    string text;
    EventNode* next;
};

class EventLog {
private:
    EventNode* head;
    EventNode* tail;
    int count;

public:
    EventLog() : head(nullptr), tail(nullptr), count(0) {}
    ~EventLog() { clear(); }

    int size() const { return count; }

    void add(int time, const string& text) {
        EventNode* node = new EventNode;
        node->time = time;
        node->text = text;
        node->next = nullptr;
        if (head == nullptr) head = tail = node;
        else {
            tail->next = node;
            tail = node;
        }
        count++;
    }

    void print() const {
        if (head == nullptr) {
            cout << "  (event log is empty)\n";
            return;
        }
        for (EventNode* current = head; current != nullptr; current = current->next) {
            cout << "  [t=" << setw(3) << current->time << " min] " << current->text << "\n";
        }
    }

    void clear() {
        while (head != nullptr) {
            EventNode* next = head->next;
            delete head;
            head = next;
        }
        tail = nullptr;
        count = 0;
    }
};

// =====================================================================================
// SECTION 6: AVL TREE  - index of incidents by unique ID
// =====================================================================================

struct AVLNode {
    int key;
    Incident* incident;       // points into IncidentList (nullptr in the demo tree)
    int height;               // height of a leaf = 1
    AVLNode* left;
    AVLNode* right;
};

class IncidentAVL {
private:
    AVLNode* root;
    int nodeCount;
    bool showRotations;

    int height(AVLNode* node) const { return node == nullptr ? 0 : node->height; }

    int balanceFactor(AVLNode* node) const {
        if (node == nullptr) return 0;
        return height(node->left) - height(node->right);
    }

    void updateHeight(AVLNode* node) {
        int leftHeight = height(node->left);
        int rightHeight = height(node->right);
        node->height = 1 + (leftHeight > rightHeight ? leftHeight : rightHeight);
    }

    // Right rotation at y (left child x moves up, x's right subtree B moves to y):
    //        y                  x
    //       / \                / \     .
    //      x   C      ==>     A   y
    //     / \                    / \   .
    //    A   B                  B   C
    AVLNode* rotateRight(AVLNode* y) {
        AVLNode* x = y->left;
        AVLNode* B = x->right;
        x->right = y;
        y->left = B;
        updateHeight(y);
        updateHeight(x);
        return x;
    }

    // Left rotation at x (right child y moves up, y's left subtree B moves to x):
    //      x                    y
    //     / \                  / \     .
    //    A   y      ==>       x   C
    //       / \              / \       .
    //      B   C            A   B
    AVLNode* rotateLeft(AVLNode* x) {
        AVLNode* y = x->right;
        AVLNode* B = y->left;
        y->left = x;
        x->right = B;
        updateHeight(x);
        updateHeight(y);
        return y;
    }

    // Restores the AVL property at 'node' (used after both insertion and deletion)
    AVLNode* rebalance(AVLNode* node) {
        updateHeight(node);
        int balance = balanceFactor(node);

        if (balance > 1) {                                   // left side too tall
            if (balanceFactor(node->left) >= 0) {
                if (showRotations) cout << "    [AVL] LL case at node " << node->key << " -> right rotation\n";
                return rotateRight(node);
            }
            if (showRotations) cout << "    [AVL] LR case at node " << node->key << " -> left rotation on "
                                    << node->left->key << ", then right rotation\n";
            node->left = rotateLeft(node->left);
            return rotateRight(node);
        }
        if (balance < -1) {                                  // right side too tall
            if (balanceFactor(node->right) <= 0) {
                if (showRotations) cout << "    [AVL] RR case at node " << node->key << " -> left rotation\n";
                return rotateLeft(node);
            }
            if (showRotations) cout << "    [AVL] RL case at node " << node->key << " -> right rotation on "
                                    << node->right->key << ", then left rotation\n";
            node->right = rotateRight(node->right);
            return rotateLeft(node);
        }
        return node;
    }

    AVLNode* insertNode(AVLNode* node, int key, Incident* incident, bool& inserted) {
        if (node == nullptr) {
            AVLNode* newNode = new AVLNode;
            newNode->key = key;
            newNode->incident = incident;
            newNode->height = 1;
            newNode->left = newNode->right = nullptr;
            inserted = true;
            return newNode;
        }
        if (key < node->key) node->left = insertNode(node->left, key, incident, inserted);
        else if (key > node->key) node->right = insertNode(node->right, key, incident, inserted);
        else {
            inserted = false;                                // duplicate ID
            return node;
        }
        return rebalance(node);
    }

    AVLNode* minNode(AVLNode* node) const {
        while (node->left != nullptr) node = node->left;
        return node;
    }

    AVLNode* deleteNode(AVLNode* node, int key, bool& deleted) {
        if (node == nullptr) {
            deleted = false;
            return nullptr;
        }
        if (key < node->key) node->left = deleteNode(node->left, key, deleted);
        else if (key > node->key) node->right = deleteNode(node->right, key, deleted);
        else {
            deleted = true;
            if (node->left == nullptr || node->right == nullptr) {   // 0 or 1 child
                AVLNode* child = (node->left != nullptr) ? node->left : node->right;
                delete node;
                return child;
            }
            // 2 children: copy in-order successor, then delete the successor
            AVLNode* successor = minNode(node->right);
            node->key = successor->key;
            node->incident = successor->incident;
            bool dummy = false;
            node->right = deleteNode(node->right, successor->key, dummy);
        }
        return rebalance(node);
    }

    void inorder(AVLNode* node) const {
        if (node == nullptr) return;
        inorder(node->left);
        cout << node->key << " ";
        inorder(node->right);
    }

    void preorder(AVLNode* node) const {
        if (node == nullptr) return;
        cout << node->key << " ";
        preorder(node->left);
        preorder(node->right);
    }

    void postorder(AVLNode* node) const {
        if (node == nullptr) return;
        postorder(node->left);
        postorder(node->right);
        cout << node->key << " ";
    }

    void printSideways(AVLNode* node, int depth) const {    // right subtree printed on top
        if (node == nullptr) return;
        printSideways(node->right, depth + 1);
        for (int i = 0; i < depth; i++) cout << "        ";
        cout << node->key << "(h" << node->height << ")\n";
        printSideways(node->left, depth + 1);
    }

    bool checkAVL(AVLNode* node, int low, int high) const {  // used by tests
        if (node == nullptr) return true;
        if (node->key <= low || node->key >= high) return false;
        int balance = balanceFactor(node);
        if (balance > 1 || balance < -1) return false;
        return checkAVL(node->left, low, node->key) && checkAVL(node->right, node->key, high);
    }

    void destroy(AVLNode* node) {
        if (node == nullptr) return;
        destroy(node->left);
        destroy(node->right);
        delete node;
    }

public:
    IncidentAVL() : root(nullptr), nodeCount(0), showRotations(false) {}
    ~IncidentAVL() { clear(); }

    void setShowRotations(bool show) { showRotations = show; }
    int size() const { return nodeCount; }
    int getHeight() const { return height(root); }

    bool insert(int key, Incident* incident) {
        bool inserted = false;
        root = insertNode(root, key, incident, inserted);
        if (inserted) nodeCount++;
        return inserted;
    }

    AVLNode* findNode(int key) const {                       // iterative search O(log n)
        AVLNode* current = root;
        while (current != nullptr) {
            if (key == current->key) return current;
            current = (key < current->key) ? current->left : current->right;
        }
        return nullptr;
    }

    Incident* search(int key) const {
        AVLNode* node = findNode(key);
        return node == nullptr ? nullptr : node->incident;
    }

    bool remove(int key) {
        bool deleted = false;
        root = deleteNode(root, key, deleted);
        if (deleted) nodeCount--;
        return deleted;
    }

    void printInorder() const   { inorder(root);   cout << "\n"; }
    void printPreorder() const  { preorder(root);  cout << "\n"; }
    void printPostorder() const { postorder(root); cout << "\n"; }
    void printStructure() const {
        if (root == nullptr) cout << "  (empty tree)\n";
        else printSideways(root, 1);
    }
    bool isValidAVL() const { return checkAVL(root, -INF, INF); }

    void clear() {
        destroy(root);
        root = nullptr;
        nodeCount = 0;
    }
};

// =====================================================================================
// SECTION 7: BINARY MAX HEAP  - priority queue of WAITING incidents
// =====================================================================================

// Tie-breaking rule: higher priority -> higher severity -> received earlier -> smaller ID
bool hasHigherPriority(const Incident* a, const Incident* b) {
    if (a->priority != b->priority) return a->priority > b->priority;
    if (a->severity != b->severity) return a->severity > b->severity;
    if (a->timeReceived != b->timeReceived) return a->timeReceived < b->timeReceived;
    return a->id < b->id;
}

class IncidentMaxHeap {
private:
    Incident* data[MAX_HEAP_SIZE];      // array representation of a complete binary tree
    int count;

    int parent(int i) const { return (i - 1) / 2; }
    int leftChild(int i) const { return 2 * i + 1; }
    int rightChild(int i) const { return 2 * i + 2; }

    void swapItems(int i, int j) {
        Incident* temp = data[i];
        data[i] = data[j];
        data[j] = temp;
    }

    void siftUp(int i) {
        while (i > 0 && hasHigherPriority(data[i], data[parent(i)])) {
            swapItems(i, parent(i));
            i = parent(i);
        }
    }

    void siftDown(int i) {
        while (true) {
            int largest = i;
            int left = leftChild(i);
            int right = rightChild(i);
            if (left < count && hasHigherPriority(data[left], data[largest])) largest = left;
            if (right < count && hasHigherPriority(data[right], data[largest])) largest = right;
            if (largest == i) return;
            swapItems(i, largest);
            i = largest;
        }
    }

public:
    IncidentMaxHeap() : count(0) {}

    bool isEmpty() const { return count == 0; }
    bool isFull() const { return count == MAX_HEAP_SIZE; }
    int size() const { return count; }
    Incident* getAt(int i) const { return (i >= 0 && i < count) ? data[i] : nullptr; }
    void clear() { count = 0; }

    bool insert(Incident* incident) {                       // O(log n)
        if (isFull()) return false;
        data[count] = incident;
        count++;
        siftUp(count - 1);
        return true;
    }

    Incident* peek() const { return isEmpty() ? nullptr : data[0]; }

    Incident* extractMax() {                                // O(log n)
        if (isEmpty()) return nullptr;
        Incident* top = data[0];
        count--;
        if (count > 0) {
            data[0] = data[count];
            siftDown(0);
        }
        return top;
    }

    int findIndexById(int id) const {                       // O(n) linear scan of the array
        for (int i = 0; i < count; i++) {
            if (data[i]->id == id) return i;
        }
        return -1;
    }

    // Call after the incident's priority field has changed: O(n) find + O(log n) fix
    bool updatePriority(int id) {
        int index = findIndexById(id);
        if (index == -1) return false;
        siftUp(index);
        siftDown(index);
        return true;
    }

    bool removeById(int id) {
        int index = findIndexById(id);
        if (index == -1) return false;
        count--;
        if (index != count) {
            data[index] = data[count];       // move last item into the hole
            siftUp(index);
            siftDown(index);
        }
        return true;
    }

    // Bottom-up heapify (Floyd): O(n). Used when many priorities change at once.
    void rebuild() {
        for (int i = count / 2 - 1; i >= 0; i--) siftDown(i);
    }

    bool isValidHeap() const {                              // used by tests
        for (int i = 1; i < count; i++) {
            if (hasHigherPriority(data[i], data[parent(i)])) return false;
        }
        return true;
    }
};

// =====================================================================================
// SECTION 8: SORTING (Insertion sort and Merge sort) AND BINARY SEARCH
//   All reports are converted into an array of ReportItem and sorted with these two
//   functions. Order: key1 (ascending or descending), then key2 descending, then key3
//   ascending. Both algorithms are stable.
// =====================================================================================

struct ReportItem {
    int ref;        // index of the original record (incident, shelter, edge, ...)
    double key1;    // main sort key
    int key2;       // first tie-breaker (larger first)
    int key3;       // second tie-breaker (smaller first)
};

long long sortComparisons = 0;   // counts comparisons so the two algorithms can be compared

bool comesBefore(const ReportItem& a, const ReportItem& b, bool descending) {
    sortComparisons++;
    if (a.key1 != b.key1) return descending ? (a.key1 > b.key1) : (a.key1 < b.key1);
    if (a.key2 != b.key2) return a.key2 > b.key2;
    return a.key3 < b.key3;
}

// Insertion sort: O(n^2) worst/average, O(n) best (already sorted), O(1) extra space, stable
void insertionSort(ReportItem items[], int n, bool descending) {
    for (int i = 1; i < n; i++) {
        ReportItem current = items[i];
        int j = i - 1;
        while (j >= 0 && comesBefore(current, items[j], descending)) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = current;
    }
}

void mergeHalves(ReportItem items[], ReportItem temp[], int left, int mid, int right, bool descending) {
    int i = left, j = mid + 1, k = left;
    while (i <= mid && j <= right) {
        if (comesBefore(items[j], items[i], descending)) temp[k++] = items[j++];   // right strictly first
        else temp[k++] = items[i++];                                               // keeps stability
    }
    while (i <= mid) temp[k++] = items[i++];
    while (j <= right) temp[k++] = items[j++];
    for (int x = left; x <= right; x++) items[x] = temp[x];
}

void mergeSortRecursive(ReportItem items[], ReportItem temp[], int left, int right, bool descending) {
    if (left >= right) return;
    int mid = left + (right - left) / 2;
    mergeSortRecursive(items, temp, left, mid, descending);
    mergeSortRecursive(items, temp, mid + 1, right, descending);
    mergeHalves(items, temp, left, mid, right, descending);
}

// Merge sort: O(n log n) in every case, O(n) extra space (temp array), stable
void mergeSort(ReportItem items[], int n, bool descending) {
    if (n < 2) return;
    ReportItem* temp = new ReportItem[n];
    mergeSortRecursive(items, temp, 0, n - 1, descending);
    delete[] temp;
}

// =====================================================================================
// SECTION 9: CAMPUS GRAPH (ADJACENCY MATRIX)
// =====================================================================================

class CampusGraph {
public:
    Location locations[MAX_NODES];
    Edge adj[MAX_NODES][MAX_NODES];      // adj[u][v] describes the link u <-> v
    int numLocations;
    int numEdges;

    CampusGraph() { clear(); }

    void clear() {
        numLocations = 0;
        numEdges = 0;
        for (int i = 0; i < MAX_NODES; i++) {
            for (int j = 0; j < MAX_NODES; j++) {
                adj[i][j].exists = false;
                adj[i][j].distance = 0;
                adj[i][j].capacity = 0;
                adj[i][j].status = OPEN;
                adj[i][j].load = 0;
            }
        }
    }

    bool isValidLocation(int id) const { return id >= 0 && id < numLocations; }

    int addLocation(const string& name, int type, int population) {
        if (numLocations >= MAX_NODES) return -1;
        int id = numLocations;
        locations[id].id = id;
        locations[id].name = name;
        locations[id].type = type;
        locations[id].population = population;
        locations[id].waiting = population;
        locations[id].unservedReason = "";
        numLocations++;
        return id;
    }

    bool addConnection(int u, int v, int distance, int capacity, int status) {
        if (!isValidLocation(u) || !isValidLocation(v) || u == v) return false;
        if (adj[u][v].exists || distance <= 0 || capacity <= 0) return false;
        if (status < OPEN || status > HAZARDOUS) return false;
        Edge edge;
        edge.exists = true;
        edge.distance = distance;
        edge.capacity = capacity;
        edge.status = status;
        edge.load = 0;
        adj[u][v] = edge;                 // undirected: store both directions
        adj[v][u] = edge;
        numEdges++;
        return true;
    }

    bool hasEdge(int u, int v) const {
        return isValidLocation(u) && isValidLocation(v) && adj[u][v].exists;
    }

    // A link may be used for evacuation / travel only if it is OPEN or CONGESTED
    bool isUsable(int u, int v) const {
        return adj[u][v].exists && (adj[u][v].status == OPEN || adj[u][v].status == CONGESTED);
    }

    int effectiveCost(int u, int v) const {
        if (!isUsable(u, v)) return INF;
        int cost = adj[u][v].distance;
        if (adj[u][v].status == CONGESTED) cost += cost * CONGESTION_PENALTY_PERCENT / 100;
        return cost;
    }

    void setStatus(int u, int v, int status) {
        adj[u][v].status = status;
        adj[v][u].status = status;
    }

    void addLoad(int u, int v, int people) {
        adj[u][v].load += people;
        adj[v][u].load = adj[u][v].load;
    }

    // ---------- BFS (uses our IntQueue). level[v] = number of links from start, -1 if unreachable
    int bfs(int start, int order[], int level[]) const {
        bool visited[MAX_NODES];
        for (int i = 0; i < numLocations; i++) {
            visited[i] = false;
            level[i] = -1;
        }
        int count = 0;
        IntQueue queue;
        visited[start] = true;
        level[start] = 0;
        queue.enqueue(start);
        while (!queue.isEmpty()) {
            int u = queue.dequeue();
            order[count++] = u;
            for (int v = 0; v < numLocations; v++) {          // scan row u of the matrix
                if (!visited[v] && isUsable(u, v)) {
                    visited[v] = true;
                    level[v] = level[u] + 1;
                    queue.enqueue(v);
                }
            }
        }
        return count;
    }

    // ---------- Recursive DFS
    void dfsRecursive(int current, bool visited[], int order[], int& count) const {
        visited[current] = true;
        order[count++] = current;
        for (int v = 0; v < numLocations; v++) {
            if (!visited[v] && isUsable(current, v)) {
                dfsRecursive(v, visited, order, count);
            }
        }
    }

    int dfs(int start, int order[]) const {
        bool visited[MAX_NODES];
        for (int i = 0; i < numLocations; i++) visited[i] = false;
        int count = 0;
        dfsRecursive(start, visited, order, count);
        return count;
    }

    // Number of connected components (over usable links); componentOf[v] = component number
    int countComponents(int componentOf[]) const {
        bool visited[MAX_NODES];
        int order[MAX_NODES];
        for (int i = 0; i < numLocations; i++) visited[i] = false;
        int components = 0;
        for (int start = 0; start < numLocations; start++) {
            if (visited[start]) continue;
            int count = 0;
            dfsRecursive(start, visited, order, count);
            for (int k = 0; k < count; k++) componentOf[order[k]] = components;
            components++;
        }
        return components;
    }

    // ---------- Dijkstra's shortest path, O(V^2) version that suits an adjacency matrix
    void dijkstra(int source, int dist[], int prev[]) const {
        bool finalised[MAX_NODES];
        for (int i = 0; i < numLocations; i++) {
            dist[i] = INF;
            prev[i] = -1;
            finalised[i] = false;
        }
        dist[source] = 0;
        for (int step = 0; step < numLocations; step++) {
            int u = -1;
            int best = INF;
            for (int i = 0; i < numLocations; i++) {          // pick closest unfinalised node
                if (!finalised[i] && dist[i] < best) {
                    best = dist[i];
                    u = i;
                }
            }
            if (u == -1) break;                               // remaining nodes unreachable
            finalised[u] = true;
            for (int v = 0; v < numLocations; v++) {          // relax all neighbours of u
                if (!finalised[v] && isUsable(u, v)) {
                    int newDistance = dist[u] + effectiveCost(u, v);
                    if (newDistance < dist[v]) {
                        dist[v] = newDistance;
                        prev[v] = u;
                    }
                }
            }
        }
    }

    // ---------- Route reconstruction with a stack: walk prev[] backwards, pop to get forward order
    bool buildPath(const int prev[], int source, int dest, int path[], int& length) const {
        length = 0;
        if (!isValidLocation(source) || !isValidLocation(dest)) return false;
        if (dest != source && prev[dest] == -1) return false;          // unreachable
        IntStack stack;
        int current = dest;
        while (current != -1) {
            stack.push(current);
            if (current == source) break;
            current = prev[current];
        }
        if (current != source) return false;
        while (!stack.isEmpty()) {
            path[length] = stack.pop();
            length++;
        }
        return true;
    }

    int calculateRouteCost(const int path[], int length) const {
        int total = 0;
        for (int i = 0; i + 1 < length; i++) {
            int cost = effectiveCost(path[i], path[i + 1]);
            if (cost >= INF) return INF;
            total += cost;
        }
        return total;
    }

    bool routeIsSafe(const int path[], int length) const {
        for (int i = 0; i + 1 < length; i++) {
            if (!isUsable(path[i], path[i + 1])) return false;
        }
        return true;
    }

    bool routeUsesEdge(const int path[], int length, int u, int v) const {
        for (int i = 0; i + 1 < length; i++) {
            if ((path[i] == u && path[i + 1] == v) || (path[i] == v && path[i + 1] == u)) return true;
        }
        return false;
    }
};

// =====================================================================================
// SECTION 10: INPUT HELPERS (reject invalid input)
// =====================================================================================

// Converts text to int; rejects empty text, letters, extra characters and overflow
bool parseIntStrict(const string& text, int& value) {
    int start = 0;
    int end = (int)text.size() - 1;
    while (start <= end && (text[start] == ' ' || text[start] == '\t')) start++;
    while (end >= start && (text[end] == ' ' || text[end] == '\t' || text[end] == '\r')) end--;
    if (start > end) return false;
    bool negative = false;
    if (text[start] == '-' || text[start] == '+') {
        negative = (text[start] == '-');
        start++;
        if (start > end) return false;
    }
    long long result = 0;
    for (int i = start; i <= end; i++) {
        if (text[i] < '0' || text[i] > '9') return false;
        result = result * 10 + (text[i] - '0');
        if (result > 1000000000LL) return false;
    }
    value = (int)(negative ? -result : result);
    return true;
}

int readInt(const string& prompt, int minValue, int maxValue) {
    while (true) {
        cout << prompt;
        string line;
        if (!getline(cin, line)) {
            cout << "\nInput stream closed. Exiting program.\n";
            exit(0);
        }
        int value;
        if (!parseIntStrict(line, value)) {
            cout << "  [INVALID INPUT] Please enter a whole number.\n";
        } else if (value < minValue || value > maxValue) {
            cout << "  [INVALID INPUT] Value must be between " << minValue << " and " << maxValue << ".\n";
        } else {
            return value;
        }
    }
}

string readLine(const string& prompt) {
    cout << prompt;
    string line;
    if (!getline(cin, line)) {
        cout << "\nInput stream closed. Exiting program.\n";
        exit(0);
    }
    return line;
}

string toLowerCase(const string& text) {
    string result = text;
    for (int i = 0; i < (int)result.size(); i++) {
        if (result[i] >= 'A' && result[i] <= 'Z') result[i] = result[i] - 'A' + 'a';
    }
    return result;
}

void printLine(char symbol, int length) {
    for (int i = 0; i < length; i++) cout << symbol;
    cout << "\n";
}

void printTitle(const string& title) {
    cout << "\n";
    printLine('=', 90);
    cout << "  " << title << "\n";
    printLine('=', 90);
}

// =====================================================================================
// SECTION 11: EMERGENCY PLANNER - integrates graph, shelters, incidents and resources
// =====================================================================================

// Location IDs of the hard-coded campus (index in the adjacency matrix)
enum CampusLocationId {
    MAIN_GATE, NORTH_GATE, EAST_GATE,
    ADMIN_BLOCK, CENTRAL_LIBRARY, ENGINEERING_A, ENGINEERING_B, CS_DEPARTMENT, SCIENCE_LABS,
    LECTURE_HALLS, CAFETERIA, BOYS_HOSTEL, GIRLS_HOSTEL, MEDICAL_CENTER,
    RING_ROAD_NORTH, RING_ROAD_SOUTH, CENTRAL_PLAZA, FACULTY_CORRIDOR, PARKING_ROAD,
    SPORTS_GROUND, CRICKET_GROUND, CONVOCATION_LAWN, AUDITORIUM_LAWN, PARKING_ASSEMBLY, HOSTEL_FIELD,
    WORKSHOP
};

class EmergencyPlanner {
public:
    CampusGraph graph;
    Shelter shelters[MAX_SHELTERS];
    int numShelters;
    Resource resources[MAX_RESOURCES];     // kept sorted by ID -> binary search
    int numResources;
    IncidentList incidents;                // owns incident records
    IncidentAVL incidentIndex;             // ID -> incident record
    IncidentMaxHeap waitingQueue;          // WAITING incidents only
    AllocationList allocations;
    UndoStack undoStack;
    EventLog eventLog;
    int currentTime;                       // simulation clock (minutes)
    int nextIncidentId;
    int nextAllocationId;
    bool emergencyMode;

    EmergencyPlanner() : numShelters(0), numResources(0), currentTime(0),
                         nextIncidentId(111), nextAllocationId(1), emergencyMode(false) {}

    // -------------------------------------------------------------------------------
    // 11.1 Small helpers
    // -------------------------------------------------------------------------------
    string locName(int id) const {
        return graph.isValidLocation(id) ? graph.locations[id].name : "Unknown";
    }

    void logEvent(const string& text) { eventLog.add(currentTime, text); }

    int findShelterIndexById(int shelterId) const {
        for (int i = 0; i < numShelters; i++) {
            if (shelters[i].id == shelterId) return i;
        }
        return -1;
    }

    // Binary search: resources[] is kept sorted by ID
    int findResourceIndexById(int resourceId) const {
        int low = 0, high = numResources - 1;
        while (low <= high) {
            int mid = low + (high - low) / 2;
            if (resources[mid].id == resourceId) return mid;
            if (resources[mid].id < resourceId) low = mid + 1;
            else high = mid - 1;
        }
        return -1;
    }

    string routeToString(const int path[], int length) const {
        string text = "";
        for (int i = 0; i < length; i++) {
            if (i > 0) text += " -> ";
            text += locName(path[i]);
        }
        return text;
    }

    int countAvailableResources() const {
        int count = 0;
        for (int i = 0; i < numResources; i++) {
            if (resources[i].status == AVAILABLE) count++;
        }
        return count;
    }

    int totalWaitingEvacuees() const {
        int total = 0;
        for (int i = 0; i < graph.numLocations; i++) {
            if (graph.locations[i].type == BUILDING) total += graph.locations[i].waiting;
        }
        return total;
    }

    // -------------------------------------------------------------------------------
    // 11.2 Dataset
    // -------------------------------------------------------------------------------
    void resetAll() {
        waitingQueue.clear();          // heap and AVL hold pointers -> clear them before the list
        incidentIndex.clear();
        incidents.clear();
        allocations.clear();
        undoStack.clear();
        eventLog.clear();
        graph.clear();
        numShelters = 0;
        numResources = 0;
        currentTime = 0;
        nextIncidentId = 111;
        nextAllocationId = 1;
    }

    void addShelter(int id, const string& name, int locationId, int capacity, int occupancy) {
        Shelter s;
        s.id = id;
        s.name = name;
        s.locationId = locationId;
        s.capacity = capacity;
        s.occupancy = occupancy;
        s.initialOccupancy = occupancy;
        s.safety = SAFE;
        shelters[numShelters++] = s;
    }

    void addResource(int id, const string& name, int type, int locationId) {
        Resource r;
        r.id = id;
        r.name = name;
        r.type = type;
        r.locationId = locationId;
        r.status = AVAILABLE;
        r.assignedIncidentId = -1;
        r.travelCost = 0;
        resources[numResources++] = r;
    }

    void loadDataset(bool emergency) {
        resetAll();
        emergencyMode = emergency;

        // ---- 26 locations
        graph.addLocation("Main Gate", GATE, 0);
        graph.addLocation("North Gate", GATE, 0);
        graph.addLocation("East Gate", GATE, 0);
        graph.addLocation("Administration Block", BUILDING, 120);
        graph.addLocation("Central Library", BUILDING, 250);
        graph.addLocation("Engineering Block A", BUILDING, 300);
        graph.addLocation("Engineering Block B", BUILDING, 280);
        graph.addLocation("Computer Science Dept", BUILDING, 220);
        graph.addLocation("Science Labs Complex", BUILDING, 180);
        graph.addLocation("Lecture Hall Complex", BUILDING, 400);
        graph.addLocation("Student Cafeteria", BUILDING, 200);
        graph.addLocation("Boys Hostel", BUILDING, 350);
        graph.addLocation("Girls Hostel", BUILDING, 300);
        graph.addLocation("Medical Center", BUILDING, 60);
        graph.addLocation("Ring Road North", JUNCTION, 0);
        graph.addLocation("Ring Road South", JUNCTION, 0);
        graph.addLocation("Central Plaza", JUNCTION, 0);
        graph.addLocation("Faculty Corridor", JUNCTION, 0);
        graph.addLocation("Parking Road", JUNCTION, 0);
        graph.addLocation("Sports Complex Ground", SHELTER_POINT, 0);
        graph.addLocation("Cricket Ground Assembly", SHELTER_POINT, 0);
        graph.addLocation("Convocation Lawn", SHELTER_POINT, 0);
        graph.addLocation("Auditorium Lawn", SHELTER_POINT, 0);
        graph.addLocation("Parking Lot Assembly", SHELTER_POINT, 0);
        graph.addLocation("Hostel Field", SHELTER_POINT, 0);
        graph.addLocation("Maintenance Workshop", BUILDING, 40);

        // ---- 40 connections: (from, to, distance, capacity, status)
        graph.addConnection(MAIN_GATE, RING_ROAD_SOUTH, 4, 500, OPEN);
        graph.addConnection(MAIN_GATE, PARKING_ROAD, 3, 400, OPEN);
        graph.addConnection(NORTH_GATE, RING_ROAD_NORTH, 4, 500, OPEN);
        graph.addConnection(EAST_GATE, CENTRAL_PLAZA, 6, 400, OPEN);
        graph.addConnection(EAST_GATE, HOSTEL_FIELD, 5, 300, OPEN);
        graph.addConnection(RING_ROAD_NORTH, CENTRAL_PLAZA, 5, 600, OPEN);
        graph.addConnection(RING_ROAD_SOUTH, CENTRAL_PLAZA, 5, 600, OPEN);
        graph.addConnection(RING_ROAD_NORTH, FACULTY_CORRIDOR, 3, 200, OPEN);
        graph.addConnection(FACULTY_CORRIDOR, CENTRAL_PLAZA, 4, 200, OPEN);
        graph.addConnection(ADMIN_BLOCK, RING_ROAD_SOUTH, 3, 150, OPEN);
        graph.addConnection(ADMIN_BLOCK, PARKING_ROAD, 2, 150, OPEN);
        graph.addConnection(CENTRAL_LIBRARY, CENTRAL_PLAZA, 2, 300, OPEN);
        graph.addConnection(CENTRAL_LIBRARY, FACULTY_CORRIDOR, 3, 150, OPEN);
        graph.addConnection(ENGINEERING_A, RING_ROAD_NORTH, 3, 250, OPEN);
        graph.addConnection(ENGINEERING_A, ENGINEERING_B, 2, 200, OPEN);
        graph.addConnection(ENGINEERING_B, FACULTY_CORRIDOR, 2, 200, OPEN);
        graph.addConnection(ENGINEERING_B, SPORTS_GROUND, 6, 300, OPEN);
        graph.addConnection(CS_DEPARTMENT, FACULTY_CORRIDOR, 2, 200, OPEN);
        graph.addConnection(CS_DEPARTMENT, SCIENCE_LABS, 3, 150, OPEN);
        graph.addConnection(SCIENCE_LABS, RING_ROAD_NORTH, 4, 150, OPEN);
        graph.addConnection(LECTURE_HALLS, CENTRAL_PLAZA, 3, 400, OPEN);
        graph.addConnection(LECTURE_HALLS, CONVOCATION_LAWN, 4, 400, OPEN);
        graph.addConnection(CAFETERIA, RING_ROAD_SOUTH, 3, 250, OPEN);
        graph.addConnection(CAFETERIA, LECTURE_HALLS, 3, 200, OPEN);
        graph.addConnection(BOYS_HOSTEL, HOSTEL_FIELD, 3, 300, OPEN);
        graph.addConnection(BOYS_HOSTEL, GIRLS_HOSTEL, 4, 200, OPEN);
        graph.addConnection(GIRLS_HOSTEL, HOSTEL_FIELD, 4, 300, OPEN);
        graph.addConnection(GIRLS_HOSTEL, RING_ROAD_SOUTH, 6, 250, OPEN);
        graph.addConnection(MEDICAL_CENTER, PARKING_ROAD, 3, 100, OPEN);
        graph.addConnection(MEDICAL_CENTER, ADMIN_BLOCK, 2, 100, OPEN);
        graph.addConnection(SPORTS_GROUND, RING_ROAD_NORTH, 5, 500, OPEN);
        graph.addConnection(CRICKET_GROUND, NORTH_GATE, 3, 400, OPEN);
        graph.addConnection(CRICKET_GROUND, SCIENCE_LABS, 7, 200, OPEN);
        graph.addConnection(CONVOCATION_LAWN, CENTRAL_PLAZA, 4, 400, OPEN);
        graph.addConnection(AUDITORIUM_LAWN, CENTRAL_LIBRARY, 3, 200, OPEN);
        graph.addConnection(AUDITORIUM_LAWN, CAFETERIA, 4, 200, OPEN);
        graph.addConnection(PARKING_ASSEMBLY, PARKING_ROAD, 2, 400, OPEN);
        graph.addConnection(PARKING_ASSEMBLY, MAIN_GATE, 3, 300, OPEN);
        graph.addConnection(WORKSHOP, EAST_GATE, 5, 100, OPEN);
        graph.addConnection(WORKSHOP, BOYS_HOSTEL, 6, 100, OPEN);

        if (emergency) {   // conditions at the start of the emergency scenario
            graph.setStatus(RING_ROAD_SOUTH, CENTRAL_PLAZA, CONGESTED);   // traffic jam
            graph.setStatus(LECTURE_HALLS, CENTRAL_PLAZA, CONGESTED);     // crowding
            graph.setStatus(SCIENCE_LABS, RING_ROAD_NORTH, HAZARDOUS);    // smoke from labs fire
        }

        // ---- 6 shelters (ID, name, location, capacity, current occupancy)
        addShelter(1, "Sports Complex Ground", SPORTS_GROUND, 600, 80);
        addShelter(2, "Cricket Ground Assembly", CRICKET_GROUND, 500, 0);
        addShelter(3, "Convocation Lawn", CONVOCATION_LAWN, 400, 0);
        addShelter(4, "Auditorium Lawn", AUDITORIUM_LAWN, 250, 0);
        addShelter(5, "Parking Lot Assembly", PARKING_ASSEMBLY, 300, 0);
        addShelter(6, "Hostel Field", HOSTEL_FIELD, 350, 0);

        // ---- 6 rescue resources (sorted by ID)
        addResource(201, "Fire Truck Alpha", FIRE_TRUCK, MAIN_GATE);
        addResource(202, "Ambulance 1", AMBULANCE, MEDICAL_CENTER);
        addResource(203, "Rescue Team Bravo", RESCUE_TEAM, CENTRAL_PLAZA);
        addResource(204, "Hazmat Unit", HAZMAT_UNIT, NORTH_GATE);
        addResource(205, "Ambulance 2", AMBULANCE, EAST_GATE);
        addResource(206, "Security Response Team", SECURITY_TEAM, ADMIN_BLOCK);

        // ---- 10 incidents received between minute 1 and 25; clock now at minute 30
        currentTime = 30;
        if (emergency) {
            addIncidentRecord(101, FIRE, 5, 180, 2, SCIENCE_LABS, false);
            addIncidentRecord(102, GAS_LEAK, 4, 200, 5, CAFETERIA, false);
            addIncidentRecord(103, STRUCTURAL, 3, 280, 8, ENGINEERING_B, false);
            addIncidentRecord(104, MEDICAL, 3, 15, 1, LECTURE_HALLS, false);
            addIncidentRecord(105, FIRE, 4, 60, 12, CS_DEPARTMENT, false);
            addIncidentRecord(106, TRAPPED, 5, 25, 15, CENTRAL_LIBRARY, false);
            addIncidentRecord(107, FLOOD, 2, 350, 10, BOYS_HOSTEL, false);
            addIncidentRecord(108, OTHER_INCIDENT, 2, 40, 20, ADMIN_BLOCK, false);
            addIncidentRecord(109, TRAPPED, 3, 8, 22, GIRLS_HOSTEL, false);
            addIncidentRecord(110, CHEMICAL, 4, 20, 25, WORKSHOP, false);
        }
        logEvent(string("Dataset loaded (") + (emergency ? "EMERGENCY" : "NORMAL") + " scenario)");
    }

    // -------------------------------------------------------------------------------
    // 11.3 Display functions
    // -------------------------------------------------------------------------------
    void displayLocations() const {
        cout << "\n  " << left << setw(4) << "ID" << setw(26) << "Location" << setw(15) << "Type"
             << right << setw(11) << "Population" << setw(9) << "Waiting" << "\n  ";
        printLine('-', 65);
        for (int i = 0; i < graph.numLocations; i++) {
            const Location& loc = graph.locations[i];
            cout << "  " << left << setw(4) << loc.id << setw(26) << loc.name
                 << setw(15) << LOCATION_TYPE_NAMES[loc.type] << right;
            if (loc.type == BUILDING) cout << setw(11) << loc.population << setw(9) << loc.waiting;
            cout << "\n";
        }
    }

    void displayConnections() const {
        cout << "\n  " << left << setw(4) << "#" << setw(25) << "From" << setw(25) << "To" << right
             << setw(6) << "Dist" << setw(6) << "Cap" << "  " << left << setw(11) << "Status"
             << right << setw(6) << "Cost" << setw(6) << "Load" << "\n  ";
        printLine('-', 90);
        int number = 1;
        for (int u = 0; u < graph.numLocations; u++) {
            for (int v = u + 1; v < graph.numLocations; v++) {
                if (!graph.adj[u][v].exists) continue;
                const Edge& e = graph.adj[u][v];
                cout << "  " << left << setw(4) << number << setw(25) << locName(u) << setw(25) << locName(v)
                     << right << setw(6) << e.distance << setw(6) << e.capacity << "  "
                     << left << setw(11) << ROAD_STATUS_NAMES[e.status] << right;
                if (graph.isUsable(u, v)) cout << setw(6) << graph.effectiveCost(u, v);
                else cout << setw(6) << "-";
                cout << setw(6) << e.load << "\n";
                number++;
            }
        }
        cout << "  Total connections: " << graph.numEdges
             << "   (Cost = effective travel cost: CONGESTED +" << CONGESTION_PENALTY_PERCENT
             << "%, BLOCKED/HAZARDOUS unusable)\n";
    }

    void displayMatrix() const {
        cout << "\n  Adjacency matrix (number = effective cost, congested links include +"
             << CONGESTION_PENALTY_PERCENT << "%, X = BLOCKED, H = HAZARDOUS, . = no link)\n\n      ";
        for (int j = 0; j < graph.numLocations; j++) cout << setw(3) << j;
        cout << "\n";
        for (int i = 0; i < graph.numLocations; i++) {
            cout << "  " << setw(3) << i << " ";
            for (int j = 0; j < graph.numLocations; j++) {
                const Edge& e = graph.adj[i][j];
                if (!e.exists) cout << setw(3) << ".";
                else if (e.status == BLOCKED) cout << setw(3) << "X";
                else if (e.status == HAZARDOUS) cout << setw(3) << "H";
                else cout << setw(3) << graph.effectiveCost(i, j);
            }
            cout << "  " << locName(i) << "\n";
        }
    }

    void displayShelters() const {
        cout << "\n  " << left << setw(4) << "ID" << setw(25) << "Shelter" << setw(31) << "Location (node)"
             << right << setw(9) << "Capacity" << setw(11) << "Occupancy" << setw(7) << "Free" << "  Safety\n  ";
        printLine('-', 95);
        for (int i = 0; i < numShelters; i++) {
            const Shelter& s = shelters[i];
            cout << "  " << left << setw(4) << s.id << setw(25) << s.name
                 << setw(31) << (locName(s.locationId) + " (" + to_string(s.locationId) + ")")
                 << right << setw(9) << s.capacity << setw(11) << s.occupancy << setw(7) << (s.capacity - s.occupancy)
                 << "  " << SAFETY_NAMES[s.safety] << "\n";
        }
    }

    void displayResources() const {
        cout << "\n  " << left << setw(5) << "ID" << setw(24) << "Resource" << setw(15) << "Type"
             << setw(24) << "Current location" << setw(11) << "Status" << "Assigned incident\n  ";
        printLine('-', 95);
        for (int i = 0; i < numResources; i++) {
            const Resource& r = resources[i];
            cout << "  " << left << setw(5) << r.id << setw(24) << r.name << setw(15) << RESOURCE_TYPE_NAMES[r.type]
                 << setw(24) << locName(r.locationId) << setw(11) << RESOURCE_STATUS_NAMES[r.status];
            if (r.assignedIncidentId == -1) cout << "-";
            else cout << "#" << r.assignedIncidentId << " (travel cost " << r.travelCost << ")";
            cout << right << "\n";
        }
    }

    void printIncidentHeader() const {
        cout << "  " << left << setw(6) << "ID" << setw(19) << "Type" << setw(23) << "Location" << right
             << setw(4) << "Sev" << setw(6) << "Pop" << setw(6) << "Recv" << setw(6) << "Wait"
             << setw(6) << "Prio" << "  " << left << setw(11) << "Status" << "Resource\n  " << right;
        printLine('-', 98);
    }

    void printIncidentRow(const Incident& inc) const {
        int waited = (inc.status == WAITING) ? currentTime - inc.timeReceived : 0;
        cout << "  " << left << setw(6) << inc.id << setw(19) << INCIDENT_TYPE_NAMES[inc.type]
             << setw(23) << locName(inc.locationId) << right << setw(4) << inc.severity
             << setw(6) << inc.population << setw(6) << inc.timeReceived;
        if (inc.status == WAITING) cout << setw(6) << waited;
        else cout << setw(6) << "-";
        cout << setw(6) << inc.priority << "  " << left << setw(11) << INCIDENT_STATUS_NAMES[inc.status];
        if (inc.assignedResourceId == -1) cout << "-";
        else cout << "#" << inc.assignedResourceId;
        cout << right << "\n";
    }

    void displayIncidents() const {                    // linked-list traversal
        cout << "\n  All incident records (linked list order), clock = " << currentTime << " min\n";
        printIncidentHeader();
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            printIncidentRow(node->data);
        }
        cout << "  Total records: " << incidents.size() << "\n";
    }

    void displayHeap() const {
        cout << "\n  Binary max heap of WAITING incidents (array order, index: id[priority])\n  ";
        if (waitingQueue.isEmpty()) {
            cout << "(heap is empty)\n";
            return;
        }
        for (int i = 0; i < waitingQueue.size(); i++) {
            const Incident* inc = waitingQueue.getAt(i);
            cout << i << ":#" << inc->id << "[" << inc->priority << "]  ";
            if ((i + 1) % 6 == 0) cout << "\n  ";
        }
        cout << "\n  Heap by levels:\n";
        int levelStart = 0, levelSize = 1, level = 0;
        while (levelStart < waitingQueue.size()) {
            cout << "   level " << level << ": ";
            for (int i = levelStart; i < levelStart + levelSize && i < waitingQueue.size(); i++) {
                cout << "#" << waitingQueue.getAt(i)->id << "(" << waitingQueue.getAt(i)->priority << ") ";
            }
            cout << "\n";
            levelStart += levelSize;
            levelSize *= 2;
            level++;
        }
        const Incident* top = waitingQueue.peek();
        cout << "  Highest priority (root): #" << top->id << " " << INCIDENT_TYPE_NAMES[top->type]
             << " at " << locName(top->locationId) << ", priority " << top->priority << "\n";
    }

    void displayAllocations() const {
        cout << "\n  Evacuation assignments (allocation linked list)\n";
        if (allocations.size() == 0) {
            cout << "  (no allocations yet)\n";
            return;
        }
        cout << "  " << left << setw(6) << "Alloc" << setw(24) << "From building" << setw(25) << "To shelter"
             << right << setw(7) << "People" << setw(6) << "Cost" << "  Route\n  ";
        printLine('-', 110);
        for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
            const Allocation& a = node->data;
            cout << "  " << left << setw(6) << a.id << setw(24) << locName(a.buildingId)
                 << setw(25) << shelters[a.shelterIndex].name << right << setw(7) << a.people
                 << setw(6) << a.routeCost << "  " << routeToString(a.path, a.pathLength) << "\n";
        }
        cout << "  Allocations: " << allocations.size() << ", people still waiting: " << totalWaitingEvacuees() << "\n";
    }

    // -------------------------------------------------------------------------------
    // 11.4 Traversals, reachability and disconnected zones
    // -------------------------------------------------------------------------------
    void runBFS(int start) const {
        int order[MAX_NODES], level[MAX_NODES];
        int count = graph.bfs(start, order, level);
        cout << "\n  BFS from " << locName(start) << " (queue-based, only OPEN/CONGESTED links):\n";
        for (int i = 0; i < count; i++) {
            cout << "   " << setw(2) << (i + 1) << ". " << left << setw(26) << locName(order[i]) << right
                 << " level " << level[order[i]] << "\n";
        }
        cout << "  Reachable: " << count << " of " << graph.numLocations << " locations.\n";
        if (count < graph.numLocations) {
            cout << "  NOT reachable from " << locName(start) << ": ";
            for (int v = 0; v < graph.numLocations; v++) {
                if (level[v] == -1) cout << locName(v) << "; ";
            }
            cout << "\n";
        }
        cout << "  Shelters reachable: ";
        for (int s = 0; s < numShelters; s++) {
            if (level[shelters[s].locationId] != -1) cout << shelters[s].name << " ";
        }
        cout << "\n";
    }

    void runDFS(int start) const {
        int order[MAX_NODES];
        int count = graph.dfs(start, order);
        cout << "\n  Recursive DFS from " << locName(start) << ":\n   ";
        for (int i = 0; i < count; i++) {
            cout << locName(order[i]);
            if (i + 1 < count) cout << " -> ";
            if ((i + 1) % 4 == 0) cout << "\n   ";
        }
        int componentOf[MAX_NODES];
        int components = graph.countComponents(componentOf);
        cout << "\n  Visited " << count << " locations. Connected components in the safe network: "
             << components << "\n";
    }

    // Multi-source BFS from every SAFE shelter. disconnected[v] = true if v cannot reach any safe shelter.
    int findDisconnectedLocations(bool disconnected[]) const {
        bool visited[MAX_NODES];
        for (int i = 0; i < graph.numLocations; i++) visited[i] = false;
        IntQueue queue;
        for (int s = 0; s < numShelters; s++) {
            if (shelters[s].safety == SAFE && !visited[shelters[s].locationId]) {
                visited[shelters[s].locationId] = true;
                queue.enqueue(shelters[s].locationId);
            }
        }
        while (!queue.isEmpty()) {
            int u = queue.dequeue();
            for (int v = 0; v < graph.numLocations; v++) {
                if (!visited[v] && graph.isUsable(u, v)) {
                    visited[v] = true;
                    queue.enqueue(v);
                }
            }
        }
        int count = 0;
        for (int i = 0; i < graph.numLocations; i++) {
            disconnected[i] = !visited[i];
            if (disconnected[i]) count++;
        }
        return count;
    }

    void showDisconnectedAndUnserved() const {
        bool disconnected[MAX_NODES];
        int count = findDisconnectedLocations(disconnected);
        int componentOf[MAX_NODES];
        int components = graph.countComponents(componentOf);

        cout << "\n  Safe network has " << components << " connected component(s).\n";
        if (components > 1) {
            for (int c = 0; c < components; c++) {
                cout << "   Component " << c + 1 << ": ";
                for (int v = 0; v < graph.numLocations; v++) {
                    if (componentOf[v] == c) cout << locName(v) << "; ";
                }
                cout << "\n";
            }
        }
        cout << "\n  Locations with NO safe route to any SAFE shelter (disconnected zones): " << count << "\n";
        for (int v = 0; v < graph.numLocations; v++) {
            if (disconnected[v]) {
                cout << "   - " << locName(v) << " (" << LOCATION_TYPE_NAMES[graph.locations[v].type] << ")\n";
            }
        }

        cout << "\n  Unserved evacuees (people still waiting in buildings):\n";
        int total = 0;
        for (int v = 0; v < graph.numLocations; v++) {
            const Location& loc = graph.locations[v];
            if (loc.type == BUILDING && loc.waiting > 0) {
                cout << "   - " << left << setw(24) << loc.name << right << setw(5) << loc.waiting << " people. ";
                if (loc.unservedReason == "") cout << "Reason: not allocated yet.";
                else cout << "Reason: " << loc.unservedReason << ".";
                if (disconnected[v]) cout << " [DISCONNECTED]";
                cout << "\n";
                total += loc.waiting;
            }
        }
        cout << "  Total unserved/waiting: " << total << "\n";
    }

    // -------------------------------------------------------------------------------
    // 11.5 Evacuation routes
    // -------------------------------------------------------------------------------
    bool findRoute(int source, int dest, int path[], int& length, int& cost) const {
        int dist[MAX_NODES], prev[MAX_NODES];
        graph.dijkstra(source, dist, prev);
        if (dist[dest] >= INF) {
            length = 0;
            cost = INF;
            return false;
        }
        graph.buildPath(prev, source, dest, path, length);
        cost = graph.calculateRouteCost(path, length);
        return true;
    }

    void showRouteBetween(int source, int dest) const {
        int path[MAX_NODES], length, cost;
        if (!findRoute(source, dest, path, length, cost)) {
            cout << "  No safe route from " << locName(source) << " to " << locName(dest)
                 << " (all paths use BLOCKED/HAZARDOUS links).\n";
            return;
        }
        cout << "  Route: " << routeToString(path, length) << "\n  Total cost: " << cost << "\n  Link costs: ";
        for (int i = 0; i + 1 < length; i++) {
            cout << graph.effectiveCost(path[i], path[i + 1]);
            if (graph.adj[path[i]][path[i + 1]].status == CONGESTED) cout << "(congested)";
            if (i + 2 < length) cout << " + ";
        }
        cout << " = " << cost << "\n";
    }

    // Route from one building to every shelter, with the recommended feasible shelter
    void showRoutesFromBuilding(int building) const {
        int dist[MAX_NODES], prev[MAX_NODES];
        graph.dijkstra(building, dist, prev);
        ReportItem items[MAX_SHELTERS];
        for (int s = 0; s < numShelters; s++) {
            items[s].ref = s;
            items[s].key1 = dist[shelters[s].locationId];
            items[s].key2 = 0;
            items[s].key3 = shelters[s].id;
        }
        insertionSort(items, numShelters, false);
        cout << "\n  Routes from " << locName(building) << " to all shelters (nearest first):\n";
        bool recommended = false;
        for (int k = 0; k < numShelters; k++) {
            const Shelter& s = shelters[items[k].ref];
            int d = dist[s.locationId];
            cout << "   " << left << setw(25) << s.name << right;
            if (d >= INF) {
                cout << " NO SAFE ROUTE\n";
                continue;
            }
            int path[MAX_NODES], length;
            graph.buildPath(prev, building, s.locationId, path, length);
            cout << " cost " << setw(3) << d << "  free " << setw(4) << (s.capacity - s.occupancy)
                 << "  " << left << setw(7) << SAFETY_NAMES[s.safety] << right;
            bool feasible = (s.safety == SAFE && s.occupancy < s.capacity);
            if (feasible && !recommended) {
                cout << "  <== RECOMMENDED";
                recommended = true;
            } else if (!feasible) {
                cout << (s.safety == UNSAFE ? "  (unsafe - not used)" : "  (full - not used)");
            }
            cout << "\n      " << routeToString(path, length) << "\n";
        }
        if (!recommended) cout << "  No feasible shelter: none is reachable, safe and has free space.\n";
    }

    void showAllEvacuationRoutes() const {
        cout << "\n  Best feasible shelter for every building with waiting evacuees:\n  ";
        cout << left << setw(24) << "Building" << right << setw(8) << "Waiting" << "  " << left << setw(25)
             << "Shelter" << right << setw(6) << "Cost" << "  Route\n  ";
        printLine('-', 110);
        for (int b = 0; b < graph.numLocations; b++) {
            if (graph.locations[b].type != BUILDING || graph.locations[b].waiting == 0) continue;
            int dist[MAX_NODES], prev[MAX_NODES];
            graph.dijkstra(b, dist, prev);
            int best = -1;
            for (int s = 0; s < numShelters; s++) {
                const Shelter& sh = shelters[s];
                if (sh.safety != SAFE || sh.occupancy >= sh.capacity || dist[sh.locationId] >= INF) continue;
                if (best == -1 || dist[sh.locationId] < dist[shelters[best].locationId]) best = s;
            }
            cout << "  " << left << setw(24) << locName(b) << right << setw(8) << graph.locations[b].waiting << "  ";
            if (best == -1) {
                cout << "NO FEASIBLE SHELTER (no safe route or all reachable shelters full/unsafe)\n";
                continue;
            }
            int path[MAX_NODES], length;
            graph.buildPath(prev, b, shelters[best].locationId, path, length);
            cout << left << setw(25) << shelters[best].name << right << setw(6) << dist[shelters[best].locationId]
                 << "  " << routeToString(path, length) << "\n";
        }
    }

    // -------------------------------------------------------------------------------
    // 11.6 Shelter allocation
    // -------------------------------------------------------------------------------
    void addRouteLoad(const int path[], int length, int people) {
        for (int i = 0; i + 1 < length; i++) graph.addLoad(path[i], path[i + 1], people);
    }

    // Allocates all waiting people of one building. Returns people allocated, or -1 if invalid.
    int allocateBuilding(int buildingId, bool verbose) {
        if (!graph.isValidLocation(buildingId)) {
            cout << "  [REJECTED] Location ID " << buildingId << " does not exist.\n";
            return -1;
        }
        Location& building = graph.locations[buildingId];
        if (building.type != BUILDING) {
            cout << "  [REJECTED] " << building.name << " is a " << LOCATION_TYPE_NAMES[building.type]
                 << ", not a building with evacuees.\n";
            return -1;
        }
        if (building.waiting == 0) {
            if (verbose) cout << "  " << building.name << ": nobody is waiting (already allocated).\n";
            return 0;
        }

        int dist[MAX_NODES], prev[MAX_NODES];
        graph.dijkstra(buildingId, dist, prev);

        // Candidate shelters sorted by route cost (nearest first)
        ReportItem candidates[MAX_SHELTERS];
        for (int s = 0; s < numShelters; s++) {
            candidates[s].ref = s;
            candidates[s].key1 = dist[shelters[s].locationId];
            candidates[s].key2 = 0;
            candidates[s].key3 = shelters[s].id;
        }
        insertionSort(candidates, numShelters, false);

        if (verbose) cout << "\n  Allocating " << building.waiting << " evacuees from " << building.name << ":\n";
        int remaining = building.waiting;
        int allocatedTotal = 0;
        bool anyReachable = false;
        string rejectedNearer = "";

        for (int k = 0; k < numShelters && remaining > 0; k++) {
            Shelter& shelter = shelters[candidates[k].ref];
            int cost = dist[shelter.locationId];
            if (cost >= INF) {
                if (verbose) cout << "   - " << shelter.name << ": no safe route (skipped)\n";
                continue;
            }
            anyReachable = true;
            if (shelter.safety == UNSAFE) {
                if (verbose) cout << "   - " << shelter.name << " (cost " << cost << "): UNSAFE -> skipped\n";
                rejectedNearer += shelter.name + " is UNSAFE; ";
                continue;
            }
            int freeSpace = shelter.capacity - shelter.occupancy;
            if (freeSpace <= 0) {
                if (verbose) cout << "   - " << shelter.name << " (cost " << cost << "): FULL ("
                                  << shelter.occupancy << "/" << shelter.capacity << ") -> skipped\n";
                rejectedNearer += shelter.name + " is FULL; ";
                continue;
            }

            int amount = (remaining < freeSpace) ? remaining : freeSpace;   // never exceed capacity
            Allocation record;
            record.id = nextAllocationId++;
            record.buildingId = buildingId;
            record.shelterIndex = candidates[k].ref;
            record.people = amount;
            graph.buildPath(prev, buildingId, shelter.locationId, record.path, record.pathLength);
            record.routeCost = graph.calculateRouteCost(record.path, record.pathLength);
            allocations.insertAtEnd(record);

            shelter.occupancy += amount;
            building.waiting -= amount;
            remaining -= amount;
            allocatedTotal += amount;
            addRouteLoad(record.path, record.pathLength, amount);

            if (verbose) {
                cout << "   + Allocation #" << record.id << ": " << amount << " people -> " << shelter.name
                     << " (route cost " << record.routeCost << ", occupancy now " << shelter.occupancy << "/"
                     << shelter.capacity << ")\n     Route: " << routeToString(record.path, record.pathLength) << "\n";
                if (rejectedNearer != "") {
                    cout << "     Why this alternative: nearer option(s) rejected -> " << rejectedNearer
                         << "this is the next lowest-cost SAFE shelter with free space.\n";
                }
            }
            logEvent("Allocated " + to_string(amount) + " people from " + building.name + " to " + shelter.name);
            if (remaining > 0) rejectedNearer += shelter.name + " became FULL; ";
        }

        if (remaining > 0) {
            if (!anyReachable) building.unservedReason = "no safe route to any shelter (location disconnected)";
            else building.unservedReason = "all reachable shelters are full or unsafe";
            if (verbose) cout << "   ! UNSERVED: " << remaining << " people remain at " << building.name
                              << ". Reason: " << building.unservedReason << ".\n";
            logEvent(to_string(remaining) + " people unserved at " + building.name + " (" + building.unservedReason + ")");
        } else {
            building.unservedReason = "";
        }
        return allocatedTotal;
    }

    int incidentRiskAt(int locationId) const {
        int risk = 0;
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            const Incident& inc = node->data;
            if (inc.locationId == locationId && (inc.status == WAITING || inc.status == DISPATCHED)) {
                risk += inc.priority;
            }
        }
        return risk;
    }

    // Allocate every building with waiting people, most at-risk building first (merge sort)
    void allocateAllBuildings(bool verbose) {
        ReportItem items[MAX_NODES];
        int n = 0;
        for (int b = 0; b < graph.numLocations; b++) {
            if (graph.locations[b].type == BUILDING && graph.locations[b].waiting > 0) {
                items[n].ref = b;
                items[n].key1 = incidentRiskAt(b);
                items[n].key2 = graph.locations[b].waiting;
                items[n].key3 = b;
                n++;
            }
        }
        if (n == 0) {
            cout << "  Nobody is waiting - all evacuees have been allocated.\n";
            return;
        }
        mergeSort(items, n, true);
        if (verbose) {
            cout << "\n  Allocation order (highest incident risk first, then larger population):\n   ";
            for (int i = 0; i < n; i++) {
                cout << locName(items[i].ref) << "[" << (int)items[i].key1 << "]";
                if (i + 1 < n) cout << ", ";
            }
            cout << "\n";
        }
        int allocated = 0;
        for (int i = 0; i < n; i++) allocated += allocateBuilding(items[i].ref, verbose);
        cout << "\n  Summary: " << allocated << " people allocated in this run; "
             << totalWaitingEvacuees() << " people still unserved.\n";
    }

    bool cancelAllocation(int allocationId, bool verbose) {
        Allocation* record = allocations.findById(allocationId);
        if (record == nullptr) {
            cout << "  [REJECTED] Allocation #" << allocationId << " does not exist.\n";
            return false;
        }
        Shelter& shelter = shelters[record->shelterIndex];
        Location& building = graph.locations[record->buildingId];
        shelter.occupancy -= record->people;
        building.waiting += record->people;
        building.unservedReason = "";
        addRouteLoad(record->path, record->pathLength, -record->people);
        if (verbose) cout << "  Allocation #" << allocationId << " cancelled: " << record->people
                          << " people returned to " << building.name << " (waiting), "
                          << shelter.name << " occupancy now " << shelter.occupancy << "/" << shelter.capacity << ".\n";
        logEvent("Cancelled allocation #" + to_string(allocationId) + " (" + to_string(record->people) +
                 " people, " + building.name + " -> " + shelter.name + ")");
        allocations.removeById(allocationId);
        return true;
    }

    bool reviseAllocation(int allocationId, int newPeople) {
        Allocation* record = allocations.findById(allocationId);
        if (record == nullptr) {
            cout << "  [REJECTED] Allocation #" << allocationId << " does not exist.\n";
            return false;
        }
        if (newPeople < 1) {
            cout << "  [REJECTED] New number of people must be at least 1 (use cancel to remove an allocation).\n";
            return false;
        }
        Shelter& shelter = shelters[record->shelterIndex];
        Location& building = graph.locations[record->buildingId];
        int difference = newPeople - record->people;
        if (difference == 0) {
            cout << "  [REJECTED] Allocation already has " << newPeople << " people.\n";
            return false;
        }
        if (difference > 0) {
            if (difference > building.waiting) {
                cout << "  [REJECTED] " << building.name << " has only " << building.waiting
                     << " people still waiting; cannot add " << difference << ".\n";
                return false;
            }
            if (shelter.safety == UNSAFE) {
                cout << "  [REJECTED] " << shelter.name << " is UNSAFE; cannot send more people there.\n";
                return false;
            }
            if (shelter.occupancy + difference > shelter.capacity) {
                cout << "  [REJECTED] " << shelter.name << " has only " << (shelter.capacity - shelter.occupancy)
                     << " free places; capacity " << shelter.capacity << " would be exceeded.\n";
                return false;
            }
        }
        shelter.occupancy += difference;
        building.waiting -= difference;
        addRouteLoad(record->path, record->pathLength, difference);
        cout << "  Allocation #" << allocationId << " revised from " << record->people << " to " << newPeople
             << " people. " << shelter.name << " occupancy " << shelter.occupancy << "/" << shelter.capacity
             << ", " << building.name << " waiting " << building.waiting << ".\n";
        logEvent("Revised allocation #" + to_string(allocationId) + " from " + to_string(record->people) +
                 " to " + to_string(newPeople) + " people");
        record->people = newPeople;
        return true;
    }

    bool changeShelterCapacity(int shelterId, int newCapacity, bool recordUndo) {
        int s = findShelterIndexById(shelterId);
        if (s == -1) {
            cout << "  [REJECTED] Shelter ID " << shelterId << " does not exist.\n";
            return false;
        }
        Shelter& shelter = shelters[s];
        if (newCapacity < 1 || newCapacity > MAX_SHELTER_CAPACITY) {
            cout << "  [REJECTED] Capacity must be between 1 and " << MAX_SHELTER_CAPACITY << ".\n";
            return false;
        }
        if (newCapacity < shelter.occupancy) {
            cout << "  [REJECTED] " << shelter.name << " already holds " << shelter.occupancy
                 << " people; capacity cannot be set below occupancy (" << newCapacity << ").\n";
            return false;
        }
        if (newCapacity == shelter.capacity) {
            cout << "  [REJECTED] Capacity is already " << newCapacity << ".\n";
            return false;
        }
        int oldCapacity = shelter.capacity;
        shelter.capacity = newCapacity;
        if (recordUndo) {
            UndoAction action;
            action.type = UNDO_SHELTER_CAPACITY;
            action.a = shelterId;
            action.b = -1;
            action.oldValue = oldCapacity;
            action.newValue = newCapacity;
            action.description = "Capacity of " + shelter.name + " " + to_string(oldCapacity) + " -> " + to_string(newCapacity);
            undoStack.push(action);
        }
        cout << "  " << shelter.name << " capacity changed " << oldCapacity << " -> " << newCapacity
             << " (occupancy " << shelter.occupancy << ").\n";
        logEvent("Shelter " + shelter.name + " capacity " + to_string(oldCapacity) + " -> " + to_string(newCapacity));
        return true;
    }

    bool changeShelterSafety(int shelterId, int safety) {
        int s = findShelterIndexById(shelterId);
        if (s == -1) {
            cout << "  [REJECTED] Shelter ID " << shelterId << " does not exist.\n";
            return false;
        }
        if (safety != SAFE && safety != UNSAFE) {
            cout << "  [REJECTED] Invalid safety status.\n";
            return false;
        }
        if (shelters[s].safety == safety) {
            cout << "  [REJECTED] " << shelters[s].name << " is already " << SAFETY_NAMES[safety] << ".\n";
            return false;
        }
        shelters[s].safety = safety;
        cout << "  " << shelters[s].name << " is now " << SAFETY_NAMES[safety] << ".\n";
        logEvent("Shelter " + shelters[s].name + " marked " + SAFETY_NAMES[safety]);
        if (safety == SAFE) return true;

        // Shelter became UNSAFE: move every group allocated there to another shelter
        int total = allocations.size();
        int* ids = new int[total + 1];
        int* buildings = new int[total + 1];
        int count = 0;
        for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
            if (node->data.shelterIndex == s) {
                ids[count] = node->data.id;
                buildings[count] = node->data.buildingId;
                count++;
            }
        }
        if (count == 0) cout << "  No allocations used this shelter.\n";
        for (int i = 0; i < count; i++) {
            cout << "  Moving group of allocation #" << ids[i] << " away from unsafe shelter.\n";
            cancelAllocation(ids[i], true);
        }
        for (int i = 0; i < count; i++) {
            bool alreadyDone = false;                     // same building may appear twice
            for (int j = 0; j < i; j++) if (buildings[j] == buildings[i]) alreadyDone = true;
            if (!alreadyDone) allocateBuilding(buildings[i], true);
        }
        delete[] ids;
        delete[] buildings;
        return true;
    }

    // -------------------------------------------------------------------------------
    // 11.7 Road updates, re-routing and undo
    // -------------------------------------------------------------------------------
    bool changeRoadStatus(int u, int v, int newStatus, bool recordUndo) {
        if (!graph.isValidLocation(u) || !graph.isValidLocation(v)) {
            cout << "  [REJECTED] Location ID out of range (valid 0-" << graph.numLocations - 1 << ").\n";
            return false;
        }
        if (!graph.hasEdge(u, v)) {
            cout << "  [REJECTED] There is no road/corridor between " << locName(u) << " and " << locName(v) << ".\n";
            return false;
        }
        if (newStatus < OPEN || newStatus > HAZARDOUS) {
            cout << "  [REJECTED] Invalid road status code " << newStatus << ".\n";
            return false;
        }
        int oldStatus = graph.adj[u][v].status;
        if (oldStatus == newStatus) {
            cout << "  [REJECTED] Link is already " << ROAD_STATUS_NAMES[newStatus] << ".\n";
            return false;
        }
        graph.setStatus(u, v, newStatus);
        if (recordUndo) {
            UndoAction action;
            action.type = UNDO_ROAD_STATUS;
            action.a = u;
            action.b = v;
            action.oldValue = oldStatus;
            action.newValue = newStatus;
            action.description = "Road " + locName(u) + " <-> " + locName(v) + " " +
                                 ROAD_STATUS_NAMES[oldStatus] + " -> " + ROAD_STATUS_NAMES[newStatus];
            undoStack.push(action);
        }
        cout << "  Road " << locName(u) << " <-> " << locName(v) << " changed "
             << ROAD_STATUS_NAMES[oldStatus] << " -> " << ROAD_STATUS_NAMES[newStatus] << ".\n";
        logEvent("Road " + locName(u) + " <-> " + locName(v) + " " + ROAD_STATUS_NAMES[oldStatus] +
                 " -> " + ROAD_STATUS_NAMES[newStatus]);
        revalidateAllocations();
        return true;
    }

    // After a road change: refresh route costs, re-route allocations that use unsafe links,
    // and re-allocate groups whose shelter can no longer be reached.
    void revalidateAllocations() {
        int total = allocations.size();
        if (total == 0) return;
        int* invalidIds = new int[total];
        int invalidCount = 0;
        for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
            Allocation& a = node->data;
            if (graph.routeIsSafe(a.path, a.pathLength)) a.routeCost = graph.calculateRouteCost(a.path, a.pathLength);
            else invalidIds[invalidCount++] = a.id;
        }
        if (invalidCount == 0) {
            cout << "  All " << total << " existing allocations still use safe routes (costs refreshed).\n";
            delete[] invalidIds;
            return;
        }
        cout << "  " << invalidCount << " allocation(s) used the changed link and must be re-planned:\n";
        for (int i = 0; i < invalidCount; i++) {
            Allocation* a = allocations.findById(invalidIds[i]);
            if (a == nullptr) continue;
            int shelterLocation = shelters[a->shelterIndex].locationId;
            int newPath[MAX_NODES], newLength, newCost;
            if (shelters[a->shelterIndex].safety == SAFE &&
                findRoute(a->buildingId, shelterLocation, newPath, newLength, newCost)) {
                int oldCost = a->routeCost;
                addRouteLoad(a->path, a->pathLength, -a->people);
                for (int k = 0; k < newLength; k++) a->path[k] = newPath[k];
                a->pathLength = newLength;
                a->routeCost = newCost;
                addRouteLoad(a->path, a->pathLength, a->people);
                cout << "   REROUTED allocation #" << a->id << " (" << a->people << " people, "
                     << locName(a->buildingId) << " -> " << shelters[a->shelterIndex].name << "): cost "
                     << oldCost << " -> " << newCost << "\n     New route: " << routeToString(a->path, a->pathLength) << "\n";
                logEvent("Rerouted allocation #" + to_string(a->id) + " cost " + to_string(oldCost) +
                         " -> " + to_string(newCost));
            } else {
                int building = a->buildingId;
                cout << "   Allocation #" << a->id << ": " << shelters[a->shelterIndex].name
                     << " is no longer reachable from " << locName(building) << " -> cancel and re-allocate.\n";
                cancelAllocation(a->id, true);
                allocateBuilding(building, true);
            }
        }
        delete[] invalidIds;
    }

    bool undoLastUpdate() {
        UndoAction action;
        if (!undoStack.peek(action)) {
            cout << "  Nothing to undo (stack is empty).\n";
            return false;
        }
        cout << "  Undoing: " << action.description << "\n";
        bool success = false;
        if (action.type == UNDO_ROAD_STATUS) {
            success = changeRoadStatus(action.a, action.b, action.oldValue, false);
        } else {
            int s = findShelterIndexById(action.a);
            if (s != -1 && action.oldValue < shelters[s].occupancy) {
                cout << "  [REJECTED] Cannot undo: " << shelters[s].name << " now holds " << shelters[s].occupancy
                     << " people, more than the old capacity " << action.oldValue
                     << ". Cancel or revise allocations first.\n";
                return false;
            }
            success = changeShelterCapacity(action.a, action.oldValue, false);
        }
        if (success) {
            undoStack.pop(action);
            logEvent("UNDO: " + action.description);
        }
        return success;
    }

    // -------------------------------------------------------------------------------
    // 11.8 Incidents (linked list + AVL index + max heap)
    // -------------------------------------------------------------------------------
    // priority = 50*severity + min(population,200)/2 + min(2*waitingMinutes, 60)
    int computePriority(const Incident& inc) const {
        int waited = currentTime - inc.timeReceived;
        if (waited < 0) waited = 0;
        int population = inc.population < 200 ? inc.population : 200;
        int waitScore = 2 * waited < 60 ? 2 * waited : 60;
        return 50 * inc.severity + population / 2 + waitScore;
    }

    bool addIncidentRecord(int id, int type, int severity, int population, int timeReceived,
                           int locationId, bool verbose) {
        if (type < 0 || type >= NUM_INCIDENT_TYPES) {
            cout << "  [REJECTED] Invalid incident type.\n";
            return false;
        }
        if (severity < 1 || severity > MAX_SEVERITY) {
            cout << "  [REJECTED] Severity must be 1-" << MAX_SEVERITY << " (got " << severity << ").\n";
            return false;
        }
        if (population < 0 || population > MAX_POPULATION) {
            cout << "  [REJECTED] Affected population must be 0-" << MAX_POPULATION << ".\n";
            return false;
        }
        if (!graph.isValidLocation(locationId)) {
            cout << "  [REJECTED] Location ID " << locationId << " does not exist.\n";
            return false;
        }
        if (timeReceived < 0 || timeReceived > currentTime) {
            cout << "  [REJECTED] Time received must be between 0 and the current time.\n";
            return false;
        }
        if (incidentIndex.findNode(id) != nullptr) {
            cout << "  [REJECTED] Incident ID " << id << " already exists (IDs must be unique).\n";
            return false;
        }
        if (waitingQueue.isFull()) {
            cout << "  [REJECTED] Incident queue is full.\n";
            return false;
        }
        Incident inc;
        inc.id = id;
        inc.type = type;
        inc.severity = severity;
        inc.population = population;
        inc.timeReceived = timeReceived;
        inc.locationId = locationId;
        inc.status = WAITING;
        inc.assignedResourceId = -1;
        inc.priority = computePriority(inc);

        Incident* stored = incidents.insertAtEnd(inc);   // 1. linked list owns the record
        incidentIndex.insert(id, stored);                // 2. AVL index by ID
        waitingQueue.insert(stored);                     // 3. priority queue
        if (verbose) cout << "  Registered incident #" << id << " (" << INCIDENT_TYPE_NAMES[type] << " at "
                          << locName(locationId) << "), priority " << inc.priority << ".\n";
        logEvent("Registered incident #" + to_string(id) + " " + INCIDENT_TYPE_NAMES[type] + " at " + locName(locationId));
        return true;
    }

    int registerIncident(int type, int severity, int population, int locationId) {
        int id = nextIncidentId;
        if (!addIncidentRecord(id, type, severity, population, currentTime, locationId, true)) return -1;
        nextIncidentId++;
        return id;
    }

    bool updateIncident(int id, int newSeverity, int newPopulation) {
        Incident* inc = incidentIndex.search(id);
        if (inc == nullptr) {
            cout << "  [REJECTED] Incident #" << id << " not found.\n";
            return false;
        }
        if (inc->status == COMPLETED || inc->status == CANCELLED) {
            cout << "  [REJECTED] Incident #" << id << " is " << INCIDENT_STATUS_NAMES[inc->status] << ".\n";
            return false;
        }
        if (newSeverity < 1 || newSeverity > MAX_SEVERITY || newPopulation < 0 || newPopulation > MAX_POPULATION) {
            cout << "  [REJECTED] Severity must be 1-" << MAX_SEVERITY << " and population 0-" << MAX_POPULATION << ".\n";
            return false;
        }
        int oldPriority = inc->priority;
        inc->severity = newSeverity;
        inc->population = newPopulation;
        inc->priority = computePriority(*inc);
        if (inc->status == WAITING) waitingQueue.updatePriority(id);   // sift up or down
        cout << "  Incident #" << id << " updated: severity " << newSeverity << ", population " << newPopulation
             << ", priority " << oldPriority << " -> " << inc->priority << ".\n";
        logEvent("Updated incident #" + to_string(id) + " priority " + to_string(oldPriority) + " -> " + to_string(inc->priority));
        return true;
    }

    bool advanceClock(int minutes) {
        if (minutes < 1 || minutes > 600) {
            cout << "  [REJECTED] Minutes must be between 1 and 600.\n";
            return false;
        }
        currentTime += minutes;
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            if (node->data.status == WAITING) node->data.priority = computePriority(node->data);
        }
        waitingQueue.rebuild();                                         // O(n) bottom-up heapify
        cout << "  Clock advanced by " << minutes << " min to t=" << currentTime
             << ". Waiting priorities recomputed and heap rebuilt.\n";
        logEvent("Clock advanced " + to_string(minutes) + " min; heap rebuilt");
        return true;
    }

    bool cancelIncident(int id) {
        Incident* inc = incidentIndex.search(id);
        if (inc == nullptr) {
            cout << "  [REJECTED] Incident #" << id << " not found.\n";
            return false;
        }
        if (inc->status == COMPLETED || inc->status == CANCELLED) {
            cout << "  [REJECTED] Incident #" << id << " is already " << INCIDENT_STATUS_NAMES[inc->status] << ".\n";
            return false;
        }
        if (inc->status == DISPATCHED) {
            int r = findResourceIndexById(inc->assignedResourceId);
            if (r != -1) {
                resources[r].status = AVAILABLE;
                resources[r].assignedIncidentId = -1;
                resources[r].travelCost = 0;
                cout << "  " << resources[r].name << " released from cancelled incident.\n";
            }
            inc->assignedResourceId = -1;
        } else {
            waitingQueue.removeById(id);
        }
        inc->status = CANCELLED;
        cout << "  Incident #" << id << " cancelled (record kept for history).\n";
        logEvent("Cancelled incident #" + to_string(id));
        return true;
    }

    bool deleteIncident(int id) {
        Incident* inc = incidentIndex.search(id);
        if (inc == nullptr) {
            cout << "  [REJECTED] Incident #" << id << " not found.\n";
            return false;
        }
        if (inc->status == DISPATCHED) {
            cout << "  [REJECTED] Incident #" << id << " has resource #" << inc->assignedResourceId
                 << " assigned. Complete it or release the resource first.\n";
            return false;
        }
        if (inc->status == WAITING) waitingQueue.removeById(id);  // 1. heap (holds pointer)
        incidentIndex.remove(id);                                 // 2. AVL index
        incidents.removeById(id);                                 // 3. linked list frees the record
        cout << "  Incident #" << id << " deleted from heap, AVL index and linked list.\n";
        logEvent("Deleted incident #" + to_string(id));
        return true;
    }

    // -------------------------------------------------------------------------------
    // 11.9 Rescue resources
    // -------------------------------------------------------------------------------
    // Score = travel cost from resource to incident + penalty if type is not the preferred one
    int findBestResource(const Incident* inc, int& travelCost, string& reason) const {
        travelCost = INF;
        if (countAvailableResources() == 0) {
            reason = "no rescue resource is available";
            return -1;
        }
        int dist[MAX_NODES], prev[MAX_NODES];
        graph.dijkstra(inc->locationId, dist, prev);   // undirected graph: incident->resource = resource->incident
        int best = -1, bestScore = INF, bestTravel = INF;
        for (int r = 0; r < numResources; r++) {
            if (resources[r].status != AVAILABLE) continue;
            int d = dist[resources[r].locationId];
            if (d >= INF) continue;
            int score = d;
            if (resources[r].type != PREFERRED_RESOURCE[inc->type]) score += TYPE_MISMATCH_PENALTY;
            if (score < bestScore || (score == bestScore && d < bestTravel)) {
                best = r;
                bestScore = score;
                bestTravel = d;
            }
        }
        if (best == -1) reason = "no available resource has a safe route to " + locName(inc->locationId);
        travelCost = bestTravel;
        return best;
    }

    // The ONLY function that links a resource to an incident -> double assignment is checked here
    bool assignResource(int r, Incident* inc, int travelCost, bool verbose) {
        if (r < 0 || r >= numResources || inc == nullptr) {
            cout << "  [REJECTED] Invalid resource or incident.\n";
            return false;
        }
        Resource& res = resources[r];
        if (res.status != AVAILABLE || res.assignedIncidentId != -1) {
            cout << "  [REJECTED] " << res.name << " (#" << res.id << ") is already assigned to incident #"
                 << res.assignedIncidentId << ". A resource cannot serve two active incidents.\n";
            return false;
        }
        if (inc->status != WAITING) {
            cout << "  [REJECTED] Incident #" << inc->id << " is " << INCIDENT_STATUS_NAMES[inc->status];
            if (inc->status == DISPATCHED) cout << " (already served by resource #" << inc->assignedResourceId << ")";
            cout << ".\n";
            return false;
        }
        waitingQueue.removeById(inc->id);           // no effect if it was already extracted
        res.status = BUSY;
        res.assignedIncidentId = inc->id;
        res.travelCost = travelCost;
        inc->status = DISPATCHED;
        inc->assignedResourceId = res.id;
        if (verbose) {
            cout << "  DISPATCHED " << res.name << " (#" << res.id << ", " << RESOURCE_TYPE_NAMES[res.type] << ") from "
                 << locName(res.locationId) << " -> incident #" << inc->id << " " << INCIDENT_TYPE_NAMES[inc->type]
                 << " at " << locName(inc->locationId) << " [priority " << inc->priority << "], travel cost " << travelCost;
            if (res.type != PREFERRED_RESOURCE[inc->type]) cout << " (not the ideal type, +" << TYPE_MISMATCH_PENALTY << " penalty was applied)";
            cout << "\n";
        }
        logEvent("Dispatched resource #" + to_string(res.id) + " to incident #" + to_string(inc->id));
        return true;
    }

    // Dispatch the highest-priority incident that can actually be reached by an available resource
    bool dispatchNextIncident() {
        if (waitingQueue.isEmpty()) {
            cout << "  No waiting incidents.\n";
            return false;
        }
        if (countAvailableResources() == 0) {
            cout << "  INSUFFICIENT RESOURCES: all " << numResources << " resources are busy. "
                 << waitingQueue.size() << " incident(s) stay queued by priority (next: #"
                 << waitingQueue.peek()->id << ", priority " << waitingQueue.peek()->priority << ").\n";
            return false;
        }
        int heldCount = 0;
        Incident** held = new Incident*[waitingQueue.size()];
        bool assigned = false;
        while (!waitingQueue.isEmpty() && !assigned) {
            Incident* inc = waitingQueue.extractMax();
            int travelCost;
            string reason;
            int r = findBestResource(inc, travelCost, reason);
            if (r != -1 && assignResource(r, inc, travelCost, true)) {
                assigned = true;
            } else {
                cout << "  Incident #" << inc->id << " (priority " << inc->priority << ") cannot be served now: "
                     << reason << ". It stays in the queue.\n";
                held[heldCount++] = inc;
            }
        }
        for (int i = 0; i < heldCount; i++) waitingQueue.insert(held[i]);   // put skipped incidents back
        delete[] held;
        return assigned;
    }

    int dispatchAllPossible() {
        int count = 0;
        while (dispatchNextIncident()) count++;
        cout << "  " << count << " incident(s) dispatched in this round. Available resources: "
             << countAvailableResources() << ", waiting incidents: " << waitingQueue.size() << ".\n";
        return count;
    }

    bool manualDispatch(int incidentId, int resourceId) {
        Incident* inc = incidentIndex.search(incidentId);
        if (inc == nullptr) {
            cout << "  [REJECTED] Incident #" << incidentId << " not found.\n";
            return false;
        }
        int r = findResourceIndexById(resourceId);
        if (r == -1) {
            cout << "  [REJECTED] Resource #" << resourceId << " not found.\n";
            return false;
        }
        int path[MAX_NODES], length, cost;
        if (!findRoute(resources[r].locationId, inc->locationId, path, length, cost)) {
            cout << "  [REJECTED] No safe route from " << locName(resources[r].locationId) << " to "
                 << locName(inc->locationId) << ".\n";
            return false;
        }
        return assignResource(r, inc, cost, true);
    }

    bool completeTask(int incidentId) {
        Incident* inc = incidentIndex.search(incidentId);
        if (inc == nullptr) {
            cout << "  [REJECTED] Incident #" << incidentId << " not found.\n";
            return false;
        }
        if (inc->status != DISPATCHED) {
            cout << "  [REJECTED] Incident #" << incidentId << " is " << INCIDENT_STATUS_NAMES[inc->status]
                 << "; only DISPATCHED incidents can be completed.\n";
            return false;
        }
        int r = findResourceIndexById(inc->assignedResourceId);
        if (r != -1) {
            resources[r].locationId = inc->locationId;    // team is now at the incident site
            resources[r].status = AVAILABLE;
            resources[r].assignedIncidentId = -1;
            resources[r].travelCost = 0;
        }
        inc->status = COMPLETED;
        cout << "  Incident #" << incidentId << " COMPLETED. " << (r != -1 ? resources[r].name : string("Resource"))
             << " is AVAILABLE again at " << locName(inc->locationId) << ".\n";
        logEvent("Completed incident #" + to_string(incidentId));
        return true;
    }

    bool releaseResource(int resourceId) {
        int r = findResourceIndexById(resourceId);
        if (r == -1) {
            cout << "  [REJECTED] Resource #" << resourceId << " not found.\n";
            return false;
        }
        if (resources[r].status != BUSY) {
            cout << "  [REJECTED] " << resources[r].name << " is not assigned to any incident.\n";
            return false;
        }
        Incident* inc = incidentIndex.search(resources[r].assignedIncidentId);
        if (inc != nullptr) {
            inc->status = WAITING;
            inc->assignedResourceId = -1;
            inc->priority = computePriority(*inc);
            waitingQueue.insert(inc);
        }
        cout << "  " << resources[r].name << " released (recalled). Incident #" << resources[r].assignedIncidentId
             << " returned to the waiting queue.\n";
        logEvent("Released resource #" + to_string(resourceId) + " from incident #" + to_string(resources[r].assignedIncidentId));
        resources[r].status = AVAILABLE;
        resources[r].assignedIncidentId = -1;
        resources[r].travelCost = 0;
        return true;
    }

    // -------------------------------------------------------------------------------
    // 11.10 Sorted reports
    // -------------------------------------------------------------------------------
    // Active incidents ranked by priority (merge sort)
    void reportIncidentsByPriority() const {
        int n = incidents.size();
        if (n == 0) {
            cout << "  No incidents.\n";
            return;
        }
        const Incident** refs = new const Incident*[n];
        ReportItem* items = new ReportItem[n];
        int count = 0;
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            if (node->data.status != WAITING && node->data.status != DISPATCHED) continue;
            refs[count] = &node->data;
            items[count].ref = count;
            items[count].key1 = node->data.priority;
            items[count].key2 = node->data.severity;
            items[count].key3 = node->data.timeReceived;
            count++;
        }
        mergeSort(items, count, true);
        cout << "\n  REPORT: Active incidents ranked by priority (merge sort)\n";
        printIncidentHeader();
        for (int i = 0; i < count; i++) printIncidentRow(*refs[items[i].ref]);
        if (count == 0) cout << "  (no active incidents)\n";
        delete[] refs;
        delete[] items;
    }

    // Shelters ranked by utilisation (insertion sort)
    void reportShelterUtilization() const {
        ReportItem items[MAX_SHELTERS];
        for (int s = 0; s < numShelters; s++) {
            items[s].ref = s;
            items[s].key1 = 100.0 * shelters[s].occupancy / shelters[s].capacity;
            items[s].key2 = shelters[s].occupancy;
            items[s].key3 = shelters[s].id;
        }
        insertionSort(items, numShelters, true);
        cout << "\n  REPORT: Shelter utilisation, highest first (insertion sort)\n  "
             << left << setw(25) << "Shelter" << right << setw(10) << "Occupancy" << setw(10) << "Capacity"
             << setw(9) << "Used %" << "  Safety\n  ";
        printLine('-', 70);
        for (int i = 0; i < numShelters; i++) {
            const Shelter& s = shelters[items[i].ref];
            cout << "  " << left << setw(25) << s.name << right << setw(10) << s.occupancy << setw(10) << s.capacity
                 << setw(8) << fixed << setprecision(1) << items[i].key1 << "%  " << SAFETY_NAMES[s.safety];
            if (s.occupancy == s.capacity) cout << "  FULL";
            cout << "\n";
        }
        cout.unsetf(ios::fixed);
        cout << setprecision(6);
    }

    // Busy resources ranked by travel cost to their task (insertion sort, ascending)
    void reportTasksByTravelCost() const {
        ReportItem items[MAX_RESOURCES];
        int n = 0;
        for (int r = 0; r < numResources; r++) {
            if (resources[r].status != BUSY) continue;
            const Incident* inc = incidentIndex.search(resources[r].assignedIncidentId);
            items[n].ref = r;
            items[n].key1 = resources[r].travelCost;
            items[n].key2 = (inc != nullptr) ? inc->priority : 0;
            items[n].key3 = resources[r].id;
            n++;
        }
        cout << "\n  REPORT: Active rescue tasks ranked by travel cost, shortest first (insertion sort)\n";
        if (n == 0) {
            cout << "  (no active rescue tasks)\n";
            return;
        }
        insertionSort(items, n, false);
        cout << "  " << left << setw(24) << "Resource" << setw(10) << "Incident" << setw(24) << "Incident location"
             << right << setw(8) << "Travel" << setw(10) << "Priority" << "\n  ";
        printLine('-', 76);
        for (int i = 0; i < n; i++) {
            const Resource& res = resources[items[i].ref];
            const Incident* inc = incidentIndex.search(res.assignedIncidentId);
            cout << "  " << left << setw(24) << res.name << setw(10) << ("#" + to_string(res.assignedIncidentId))
                 << setw(24) << (inc ? locName(inc->locationId) : "-") << right << setw(8) << res.travelCost
                 << setw(10) << items[i].key2 << "\n";
        }
    }

    // Zones ranked by risk = active incident priorities + waiting people/2 + 100 if disconnected (merge sort)
    void reportHighRiskZones() const {
        bool disconnected[MAX_NODES];
        findDisconnectedLocations(disconnected);
        ReportItem items[MAX_NODES];
        int n = 0;
        for (int v = 0; v < graph.numLocations; v++) {
            int incidentRisk = incidentRiskAt(v);
            int waiting = (graph.locations[v].type == BUILDING) ? graph.locations[v].waiting : 0;
            int score = incidentRisk + waiting / 2 + (disconnected[v] ? 100 : 0);
            if (score == 0) continue;
            items[n].ref = v;
            items[n].key1 = score;
            items[n].key2 = waiting;
            items[n].key3 = v;
            n++;
        }
        mergeSort(items, n, true);
        cout << "\n  REPORT: High-risk zones (merge sort). Risk = active incident priorities + waiting/2 + 100 if cut off\n  "
             << left << setw(26) << "Zone" << right << setw(10) << "Incidents" << setw(9) << "Waiting"
             << setw(14) << "Disconnected" << setw(8) << "Risk" << "\n  ";
        printLine('-', 70);
        for (int i = 0; i < n; i++) {
            int v = items[i].ref;
            cout << "  " << left << setw(26) << locName(v) << right << setw(10) << incidentRiskAt(v)
                 << setw(9) << items[i].key2 << setw(14) << (disconnected[v] ? "YES" : "no")
                 << setw(8) << (int)items[i].key1 << "\n";
        }
        if (n == 0) cout << "  (no zones at risk)\n";
    }

    // Links ranked by load / capacity (merge sort)
    void reportBottlenecks() const {
        int maxEdges = graph.numEdges;
        if (maxEdges == 0) return;
        int* edgeU = new int[maxEdges];
        int* edgeV = new int[maxEdges];
        ReportItem* items = new ReportItem[maxEdges];
        int n = 0;
        for (int u = 0; u < graph.numLocations; u++) {
            for (int v = u + 1; v < graph.numLocations; v++) {
                const Edge& e = graph.adj[u][v];
                if (!e.exists || (e.load == 0 && e.status == OPEN)) continue;
                edgeU[n] = u;
                edgeV[n] = v;
                items[n].ref = n;
                items[n].key1 = 100.0 * e.load / e.capacity;
                items[n].key2 = e.load;
                items[n].key3 = u * MAX_NODES + v;
                n++;
            }
        }
        mergeSort(items, n, true);
        cout << "\n  REPORT: Critical bottlenecks - links ranked by load/capacity (merge sort)\n  "
             << left << setw(52) << "Link" << right << setw(6) << "Load" << setw(6) << "Cap" << setw(8) << "Use %"
             << "  " << left << setw(11) << "Status" << "Note\n  ";
        printLine('-', 104);
        for (int i = 0; i < n; i++) {
            int u = edgeU[items[i].ref], v = edgeV[items[i].ref];
            const Edge& e = graph.adj[u][v];
            cout << "  " << left << setw(52) << (locName(u) + " <-> " + locName(v)) << right << setw(6) << e.load
                 << setw(6) << e.capacity << setw(7) << (int)items[i].key1 << "%  " << left << setw(11)
                 << ROAD_STATUS_NAMES[e.status];
            if (e.status == BLOCKED || e.status == HAZARDOUS) cout << "CLOSED";
            else if (e.load > e.capacity) cout << "OVERLOADED - stagger evacuation";
            else if (e.load * 100 >= 80 * e.capacity) cout << "NEAR CAPACITY";
            else if (e.status == CONGESTED) cout << "slow (+" << CONGESTION_PENALTY_PERCENT << "% cost)";
            cout << right << "\n";
        }
        if (n == 0) cout << "  (no loaded or restricted links)\n";
        delete[] edgeU;
        delete[] edgeV;
        delete[] items;
    }

    // Runs both algorithms on the same real data and compares
    void compareSortingAlgorithms() const {
        int n = 0;
        ReportItem* original = new ReportItem[incidents.size() + 1];
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            original[n].ref = node->data.id;
            original[n].key1 = node->data.priority;
            original[n].key2 = node->data.severity;
            original[n].key3 = node->data.timeReceived;
            n++;
        }
        ReportItem* a = new ReportItem[n + 1];
        ReportItem* b = new ReportItem[n + 1];
        for (int i = 0; i < n; i++) a[i] = b[i] = original[i];

        sortComparisons = 0;
        insertionSort(a, n, true);
        long long insertionComparisons = sortComparisons;
        sortComparisons = 0;
        mergeSort(b, n, true);
        long long mergeComparisons = sortComparisons;

        bool same = true;
        for (int i = 0; i < n; i++) if (a[i].ref != b[i].ref) same = false;

        cout << "\n  Sorting all " << n << " incident records by priority with both algorithms:\n"
             << "   Insertion sort order: ";
        for (int i = 0; i < n; i++) cout << a[i].ref << " ";
        cout << "\n   Merge sort order:     ";
        for (int i = 0; i < n; i++) cout << b[i].ref << " ";
        cout << "\n   Identical result: " << (same ? "YES" : "NO") << "\n"
             << "   Comparisons: insertion sort = " << insertionComparisons
             << ", merge sort = " << mergeComparisons << "\n\n";
        cout << "   Algorithm       Best        Average     Worst       Extra space  Stable  Used for\n"
             << "   Insertion sort  O(n)        O(n^2)      O(n^2)      O(1)         yes     small lists (shelters, tasks)\n"
             << "   Merge sort      O(n log n)  O(n log n)  O(n log n)  O(n)         yes     incidents, zones, bottlenecks\n";
        delete[] original;
        delete[] a;
        delete[] b;
    }

    // -------------------------------------------------------------------------------
    // 11.11 Consistency check (used by tests and menu)
    // -------------------------------------------------------------------------------
    bool checkConsistency(bool verbose) const {
        bool ok = true;
        // Shelters: occupancy = initial + allocated, never above capacity
        for (int s = 0; s < numShelters; s++) {
            int allocated = 0;
            for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
                if (node->data.shelterIndex == s) allocated += node->data.people;
            }
            if (shelters[s].occupancy > shelters[s].capacity || shelters[s].occupancy < 0 ||
                shelters[s].occupancy != shelters[s].initialOccupancy + allocated) {
                if (verbose) cout << "   ! Shelter " << shelters[s].name << " occupancy inconsistent\n";
                ok = false;
            }
        }
        // Buildings: waiting + allocated = population
        for (int b = 0; b < graph.numLocations; b++) {
            if (graph.locations[b].type != BUILDING) continue;
            int allocated = 0;
            for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
                if (node->data.buildingId == b) allocated += node->data.people;
            }
            if (graph.locations[b].waiting + allocated != graph.locations[b].population) {
                if (verbose) cout << "   ! Building " << locName(b) << " people count inconsistent\n";
                ok = false;
            }
        }
        // Resources <-> incidents must point to each other; no incident has two resources
        for (int r = 0; r < numResources; r++) {
            if (resources[r].status == BUSY) {
                const Incident* inc = incidentIndex.search(resources[r].assignedIncidentId);
                if (inc == nullptr || inc->status != DISPATCHED || inc->assignedResourceId != resources[r].id) {
                    if (verbose) cout << "   ! Resource " << resources[r].id << " link broken\n";
                    ok = false;
                }
                for (int q = r + 1; q < numResources; q++) {
                    if (resources[q].status == BUSY && resources[q].assignedIncidentId == resources[r].assignedIncidentId) {
                        if (verbose) cout << "   ! Incident served by two resources\n";
                        ok = false;
                    }
                }
            } else if (resources[r].assignedIncidentId != -1) {
                ok = false;
            }
        }
        // Heap holds exactly the WAITING incidents
        int waitingCount = 0;
        for (IncidentNode* node = incidents.getHead(); node != nullptr; node = node->next) {
            const Incident& inc = node->data;
            bool inHeap = waitingQueue.findIndexById(inc.id) != -1;
            if (inc.status == WAITING) waitingCount++;
            if ((inc.status == WAITING) != inHeap) {
                if (verbose) cout << "   ! Incident " << inc.id << " heap membership wrong\n";
                ok = false;
            }
            if (inc.status == DISPATCHED) {
                int r = findResourceIndexById(inc.assignedResourceId);
                if (r == -1 || resources[r].assignedIncidentId != inc.id) ok = false;
            }
        }
        if (waitingCount != waitingQueue.size() || !waitingQueue.isValidHeap()) ok = false;
        if (incidentIndex.size() != incidents.size() || !incidentIndex.isValidAVL()) ok = false;
        // Edge loads equal the sum of allocations using them
        int n = graph.numLocations;
        int* expected = new int[n * n];
        for (int i = 0; i < n * n; i++) expected[i] = 0;
        for (AllocationNode* node = allocations.getHead(); node != nullptr; node = node->next) {
            for (int k = 0; k + 1 < node->data.pathLength; k++) {
                int u = node->data.path[k], v = node->data.path[k + 1];
                expected[u * n + v] += node->data.people;
                expected[v * n + u] += node->data.people;
            }
        }
        for (int u = 0; u < n; u++)
            for (int v = 0; v < n; v++)
                if (graph.adj[u][v].exists && graph.adj[u][v].load != expected[u * n + v]) ok = false;
        delete[] expected;
        if (verbose) cout << "  Consistency check: " << (ok ? "ALL RECORDS CONSISTENT" : "INCONSISTENCY FOUND") << "\n";
        return ok;
    }
};

EmergencyPlanner planner;     // global: the adjacency matrix is large, so keep it off the stack

// =====================================================================================
// SECTION 12: MENU HELPERS AND SUB-MENUS (user interface only - logic is in EmergencyPlanner)
// =====================================================================================

void printLocationList() {
    cout << "\n  Locations:\n";
    for (int i = 0; i < planner.graph.numLocations; i++) {
        cout << "  " << setw(3) << i << " " << left << setw(25) << planner.locName(i) << right;
        if (i % 3 == 2) cout << "\n";
    }
    cout << "\n";
}

int chooseLocation(const string& prompt) {
    return readInt("  " + prompt + " (0-" + to_string(planner.graph.numLocations - 1) + "): ",
                   0, planner.graph.numLocations - 1);
}

int chooseBuilding(const string& prompt) {
    cout << "\n  Buildings: ";
    for (int i = 0; i < planner.graph.numLocations; i++) {
        if (planner.graph.locations[i].type == BUILDING) cout << i << "=" << planner.locName(i) << "  ";
    }
    cout << "\n";
    while (true) {
        int id = chooseLocation(prompt);
        if (planner.graph.locations[id].type == BUILDING) return id;
        cout << "  [INVALID INPUT] " << planner.locName(id) << " is not a building.\n";
    }
}

int chooseRoadStatus() {
    cout << "  Status: 0=OPEN  1=CONGESTED  2=BLOCKED  3=HAZARDOUS\n";
    return readInt("  New status (0-3): ", 0, NUM_ROAD_STATUSES - 1);
}

void displayPriorityBreakdown() {
    cout << "\n  Priority = 50*severity + min(population,200)/2 + min(2*waitingMinutes, 60)   (clock t="
         << planner.currentTime << ")\n  " << left << setw(6) << "ID" << right << setw(10) << "50*sev"
         << setw(10) << "pop part" << setw(11) << "wait part" << setw(10) << "Priority" << "\n  ";
    printLine('-', 47);
    for (IncidentNode* node = planner.incidents.getHead(); node != nullptr; node = node->next) {
        const Incident& inc = node->data;
        if (inc.status != WAITING) continue;
        int waited = planner.currentTime - inc.timeReceived;
        int pop = inc.population < 200 ? inc.population : 200;
        int waitScore = 2 * waited < 60 ? 2 * waited : 60;
        cout << "  " << left << setw(6) << inc.id << right << setw(10) << 50 * inc.severity << setw(10) << pop / 2
             << setw(11) << waitScore << setw(10) << inc.priority << "\n";
    }
}

void menuDisplayNetwork() {
    while (true) {
        cout << "\n  -- Display campus network --\n  1. Locations\n  2. Connections (distance, capacity, status, cost, load)\n"
             << "  3. Adjacency matrix\n  4. Shelters\n  5. Rescue resources\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 5);
        if (choice == 0) return;
        if (choice == 1) planner.displayLocations();
        else if (choice == 2) planner.displayConnections();
        else if (choice == 3) planner.displayMatrix();
        else if (choice == 4) planner.displayShelters();
        else planner.displayResources();
    }
}

void menuTraversals() {
    printLocationList();
    int start = chooseLocation("Start location for BFS/DFS");
    planner.runBFS(start);
    planner.runDFS(start);
}

void menuRoutes() {
    cout << "\n  -- Evacuation routes --\n  1. Routes from one building to every shelter\n"
         << "  2. Best feasible shelter for every building\n  3. Shortest safe route between any two locations\n  0. Back\n";
    int choice = readInt("  Choice: ", 0, 3);
    if (choice == 1) planner.showRoutesFromBuilding(chooseBuilding("Building"));
    else if (choice == 2) planner.showAllEvacuationRoutes();
    else if (choice == 3) {
        printLocationList();
        int a = chooseLocation("From");
        int b = chooseLocation("To");
        planner.showRouteBetween(a, b);
    }
}

void menuAllocation() {
    while (true) {
        cout << "\n  -- Shelter allocation --\n  1. Allocate one building\n  2. Allocate all buildings (highest risk first)\n"
             << "  3. View allocations\n  4. Revise an allocation\n  5. Cancel an allocation\n  6. View shelters\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 6);
        if (choice == 0) return;
        if (choice == 1) planner.allocateBuilding(chooseBuilding("Building to evacuate"), true);
        else if (choice == 2) planner.allocateAllBuildings(true);
        else if (choice == 3) planner.displayAllocations();
        else if (choice == 4) {
            planner.displayAllocations();
            int id = readInt("  Allocation ID: ", 1, 1000000);
            int people = readInt("  New number of people: ", 0, MAX_POPULATION);
            planner.reviseAllocation(id, people);
        } else if (choice == 5) {
            planner.displayAllocations();
            planner.cancelAllocation(readInt("  Allocation ID to cancel: ", 1, 1000000), true);
        } else planner.displayShelters();
    }
}

void menuRegisterIncident() {
    cout << "\n  -- Register an emergency --\n  Types: ";
    for (int t = 0; t < NUM_INCIDENT_TYPES; t++) cout << t << "=" << INCIDENT_TYPE_NAMES[t] << "  ";
    cout << "\n";
    int type = readInt("  Incident type: ", 0, NUM_INCIDENT_TYPES - 1);
    int severity = readInt("  Severity (1 = minor ... 5 = life threatening): ", 1, MAX_SEVERITY);
    int population = readInt("  Affected population: ", 0, MAX_POPULATION);
    printLocationList();
    int location = chooseLocation("Location");
    planner.registerIncident(type, severity, population, location);
}

void menuIncidents() {
    while (true) {
        cout << "\n  -- Incidents and priorities (clock t=" << planner.currentTime << ") --\n"
             << "  1. View all incident records\n  2. View priority heap\n  3. Priority formula breakdown\n"
             << "  4. Incidents ranked by priority (sorted report)\n  5. Update severity/population (updates heap)\n"
             << "  6. Advance clock (recompute priorities, rebuild heap)\n  7. Cancel an incident\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 7);
        if (choice == 0) return;
        if (choice == 1) planner.displayIncidents();
        else if (choice == 2) planner.displayHeap();
        else if (choice == 3) displayPriorityBreakdown();
        else if (choice == 4) planner.reportIncidentsByPriority();
        else if (choice == 5) {
            int id = readInt("  Incident ID: ", 1, 1000000);
            int severity = readInt("  New severity (1-5): ", 1, MAX_SEVERITY);
            int population = readInt("  New affected population: ", 0, MAX_POPULATION);
            planner.updateIncident(id, severity, population);
        } else if (choice == 6) planner.advanceClock(readInt("  Minutes to advance (1-600): ", 1, 600));
        else planner.cancelIncident(readInt("  Incident ID to cancel: ", 1, 1000000));
    }
}

void menuDispatch() {
    while (true) {
        cout << "\n  -- Dispatch rescue resources --\n  1. Dispatch next highest-priority incident\n"
             << "  2. Dispatch all possible\n  3. Manual dispatch (choose incident and resource)\n  4. View resources\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 4);
        if (choice == 0) return;
        if (choice == 1) planner.dispatchNextIncident();
        else if (choice == 2) planner.dispatchAllPossible();
        else if (choice == 3) {
            planner.displayResources();
            int incidentId = readInt("  Incident ID: ", 1, 1000000);
            int resourceId = readInt("  Resource ID: ", 1, 1000000);
            planner.manualDispatch(incidentId, resourceId);
        } else planner.displayResources();
    }
}

void menuComplete() {
    while (true) {
        cout << "\n  -- Complete / release --\n  1. Complete a rescue task (by incident ID)\n"
             << "  2. Release (recall) a resource without completing\n  3. View resources\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 3);
        if (choice == 0) return;
        if (choice == 1) planner.completeTask(readInt("  Incident ID: ", 1, 1000000));
        else if (choice == 2) planner.releaseResource(readInt("  Resource ID: ", 1, 1000000));
        else planner.displayResources();
    }
}

void menuRoads() {
    while (true) {
        cout << "\n  -- Road / corridor conditions --\n  1. View connections\n  2. Change link status\n"
             << "  3. Add a blockage\n  4. Remove a blockage\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 4);
        if (choice == 0) return;
        if (choice == 1) {
            planner.displayConnections();
            continue;
        }
        printLocationList();
        int u = chooseLocation("First end of the link");
        int v = chooseLocation("Second end of the link");
        if (choice == 2) planner.changeRoadStatus(u, v, chooseRoadStatus(), true);
        else if (choice == 3) planner.changeRoadStatus(u, v, BLOCKED, true);
        else {
            if (planner.graph.hasEdge(u, v) && planner.graph.adj[u][v].status != BLOCKED) {
                cout << "  [REJECTED] That link is not blocked (it is "
                     << ROAD_STATUS_NAMES[planner.graph.adj[u][v].status] << ").\n";
            } else {
                planner.changeRoadStatus(u, v, OPEN, true);
            }
        }
    }
}

void menuShelters() {
    while (true) {
        planner.displayShelters();
        cout << "  1. Change capacity\n  2. Change safety status\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 2);
        if (choice == 0) return;
        int id = readInt("  Shelter ID: ", 1, 1000);
        if (choice == 1) planner.changeShelterCapacity(id, readInt("  New capacity: ", 0, MAX_SHELTER_CAPACITY), true);
        else planner.changeShelterSafety(id, readInt("  0 = SAFE, 1 = UNSAFE: ", 0, 1));
    }
}

void demoAVLRotations() {
    printTitle("AVL TREE DEMONSTRATION (separate demo tree, keys only)");
    IncidentAVL tree;
    tree.setShowRotations(true);
    int keys[] = { 30, 20, 10, 40, 50, 25, 5, 7 };
    for (int i = 0; i < 8; i++) {
        cout << "  Insert " << keys[i] << "\n";
        tree.insert(keys[i], nullptr);
    }
    cout << "\n  Tree after insertions (rotated 90 degrees, root on the left, h = height):\n";
    tree.printStructure();
    cout << "  In-order  : "; tree.printInorder();
    cout << "  Pre-order : "; tree.printPreorder();
    cout << "  Post-order: "; tree.printPostorder();
    cout << "  Search 25: " << (tree.findNode(25) ? "FOUND" : "not found")
         << "   Search 99: " << (tree.findNode(99) ? "FOUND" : "not found") << "\n";
    cout << "  Insert duplicate 25: " << (tree.insert(25, nullptr) ? "inserted" : "rejected (duplicate key)") << "\n";
    cout << "\n  Delete 50 (leaf)\n";
    tree.remove(50);
    tree.printStructure();
    cout << "  Delete 20 (node with two children -> replaced by in-order successor)\n";
    tree.remove(20);
    tree.printStructure();
    cout << "  In-order after deletions: "; tree.printInorder();
    cout << "  Height " << tree.getHeight() << ", nodes " << tree.size() << ", AVL property holds: "
         << (tree.isValidAVL() ? "YES" : "NO") << "\n";
}

void menuRecords() {
    while (true) {
        cout << "\n  -- View and modify records --\n"
             << "   1. List incident records (linked-list traversal)\n   2. Search incident by ID (AVL)\n"
             << "   3. Update incident\n   4. Delete incident record\n   5. AVL index traversals and structure\n"
             << "   6. AVL rotation demonstration\n   7. View allocations\n   8. Revise allocation\n"
             << "   9. Cancel allocation\n  10. Search location by name (linear search)\n"
             << "  11. Search resource by ID (binary search)\n  12. Event log\n  13. Consistency check\n   0. Back\n";
        int choice = readInt("  Choice: ", 0, 13);
        if (choice == 0) return;
        if (choice == 1) planner.displayIncidents();
        else if (choice == 2) {
            int id = readInt("  Incident ID: ", 1, 1000000);
            Incident* inc = planner.incidentIndex.search(id);
            if (inc == nullptr) cout << "  Incident #" << id << " not found.\n";
            else {
                planner.printIncidentHeader();
                planner.printIncidentRow(*inc);
            }
        } else if (choice == 3) {
            int id = readInt("  Incident ID: ", 1, 1000000);
            int severity = readInt("  New severity (1-5): ", 1, MAX_SEVERITY);
            int population = readInt("  New affected population: ", 0, MAX_POPULATION);
            planner.updateIncident(id, severity, population);
        } else if (choice == 4) planner.deleteIncident(readInt("  Incident ID to delete: ", 1, 1000000));
        else if (choice == 5) {
            cout << "  In-order (sorted IDs): "; planner.incidentIndex.printInorder();
            cout << "  Pre-order : "; planner.incidentIndex.printPreorder();
            cout << "  Post-order: "; planner.incidentIndex.printPostorder();
            cout << "  Structure:\n";
            planner.incidentIndex.printStructure();
            cout << "  Nodes " << planner.incidentIndex.size() << ", height " << planner.incidentIndex.getHeight() << "\n";
        } else if (choice == 6) demoAVLRotations();
        else if (choice == 7) planner.displayAllocations();
        else if (choice == 8) {
            planner.displayAllocations();
            int id = readInt("  Allocation ID: ", 1, 1000000);
            planner.reviseAllocation(id, readInt("  New number of people: ", 0, MAX_POPULATION));
        } else if (choice == 9) planner.cancelAllocation(readInt("  Allocation ID: ", 1, 1000000), true);
        else if (choice == 10) {
            string text = toLowerCase(readLine("  Part of the name: "));
            int found = 0;
            for (int i = 0; i < planner.graph.numLocations; i++) {
                if (text != "" && toLowerCase(planner.locName(i)).find(text) != string::npos) {
                    cout << "   " << i << ": " << planner.locName(i) << " ("
                         << LOCATION_TYPE_NAMES[planner.graph.locations[i].type] << ")\n";
                    found++;
                }
            }
            if (found == 0) cout << "  No matching location.\n";
        } else if (choice == 11) {
            int id = readInt("  Resource ID: ", 1, 1000000);
            int r = planner.findResourceIndexById(id);
            if (r == -1) cout << "  Resource #" << id << " not found.\n";
            else cout << "  Found at array index " << r << ": " << planner.resources[r].name << ", "
                      << RESOURCE_STATUS_NAMES[planner.resources[r].status] << " at "
                      << planner.locName(planner.resources[r].locationId) << "\n";
        } else if (choice == 12) planner.eventLog.print();
        else planner.checkConsistency(true);
    }
}

void menuUndo() {
    planner.undoStack.print();
    if (planner.undoStack.isEmpty()) return;
    if (readInt("  Undo the top update? 1 = yes, 0 = no: ", 0, 1) == 1) planner.undoLastUpdate();
}

void menuReports() {
    while (true) {
        cout << "\n  -- Reports --\n  1. Incidents ranked by priority (merge sort)\n  2. Shelter utilisation (insertion sort)\n"
             << "  3. Rescue tasks by travel cost (insertion sort)\n  4. High-risk zones (merge sort)\n"
             << "  5. Critical bottlenecks (merge sort)\n  6. Evacuation assignments\n  7. Resource status\n"
             << "  8. Compare the two sorting algorithms\n  0. Back\n";
        int choice = readInt("  Choice: ", 0, 8);
        if (choice == 0) return;
        if (choice == 1) planner.reportIncidentsByPriority();
        else if (choice == 2) planner.reportShelterUtilization();
        else if (choice == 3) planner.reportTasksByTravelCost();
        else if (choice == 4) planner.reportHighRiskZones();
        else if (choice == 5) planner.reportBottlenecks();
        else if (choice == 6) planner.displayAllocations();
        else if (choice == 7) planner.displayResources();
        else planner.compareSortingAlgorithms();
    }
}

// =====================================================================================
// SECTION 13: DEMONSTRATION MODE - THE 10 MANDATORY TEST SCENARIOS
//   Each scenario reloads the emergency dataset, prints initial conditions, operation,
//   expected result, the real program output, and PASS/FAIL from automatic checks.
// =====================================================================================

void scenarioHeader(int number, const string& title, const string& initial,
                    const string& operation, const string& expected) {
    printTitle("SCENARIO " + to_string(number) + ": " + title);
    cout << "  INITIAL CONDITIONS: " << initial << "\n"
         << "  OPERATION:          " << operation << "\n"
         << "  EXPECTED RESULT:    " << expected << "\n\n  ACTUAL OUTPUT:\n";
}

bool scenarioResult(bool passed, const string& checks) {
    cout << "\n  CHECKS: " << checks << "\n  RESULT: " << (passed ? "PASS" : "FAIL") << "\n";
    return passed;
}

bool allAllocationsSafe() {
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        if (!planner.graph.routeIsSafe(node->data.path, node->data.pathLength)) return false;
        if (planner.shelters[node->data.shelterIndex].safety != SAFE) return false;
    }
    return true;
}

bool noShelterOverCapacity() {
    for (int s = 0; s < planner.numShelters; s++) {
        if (planner.shelters[s].occupancy > planner.shelters[s].capacity) return false;
    }
    return true;
}

bool scenario1_BlockedShortestRoute() {
    planner.loadDataset(true);
    scenarioHeader(1, "A previously shortest route becomes blocked",
        "Emergency dataset. Lecture Hall Complex (400 people) is closest to Convocation Lawn (capacity 400).",
        "Allocate Lecture Hall Complex, then BLOCK the first link of its shortest route while the plan is active.",
        "The allocation is re-routed automatically; the blocked link is not used by any route; the new cost is higher.");
    int path[MAX_NODES], length, oldCost;
    planner.findRoute(LECTURE_HALLS, CONVOCATION_LAWN, path, length, oldCost);
    cout << "  Shortest route BEFORE the change:\n";
    planner.showRouteBetween(LECTURE_HALLS, CONVOCATION_LAWN);
    planner.allocateBuilding(LECTURE_HALLS, true);

    int u = path[0], v = path[1];
    cout << "\n  >>> Blocking " << planner.locName(u) << " <-> " << planner.locName(v) << " (fire debris)\n";
    planner.changeRoadStatus(u, v, BLOCKED, true);

    int newPath[MAX_NODES], newLength, newCost;
    bool found = planner.findRoute(LECTURE_HALLS, CONVOCATION_LAWN, newPath, newLength, newCost);
    cout << "\n  Shortest route AFTER the change:\n";
    planner.showRouteBetween(LECTURE_HALLS, CONVOCATION_LAWN);
    planner.showRoutesFromBuilding(LECTURE_HALLS);

    bool allocationUsesBlocked = false;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        if (planner.graph.routeUsesEdge(node->data.path, node->data.pathLength, u, v)) allocationUsesBlocked = true;
    }
    bool passed = found && newCost > oldCost && !planner.graph.routeUsesEdge(newPath, newLength, u, v)
                  && !allocationUsesBlocked && allAllocationsSafe() && planner.checkConsistency(true);
    return scenarioResult(passed, "old cost " + to_string(oldCost) + ", new cost " + to_string(newCost) +
                          "; new route avoids blocked link; existing allocation re-routed; records consistent.");
}

bool scenario2_NearestShelterFull() {
    planner.loadDataset(true);
    scenarioHeader(2, "The nearest shelter is full",
        "Hostel Field (capacity 350, empty) is the nearest shelter for both hostels. Boys Hostel 350 people, Girls Hostel 300.",
        "Allocate Boys Hostel (fills Hostel Field), then allocate Girls Hostel.",
        "Hostel Field becomes exactly 350/350. Girls Hostel skips the FULL shelter, the reason is printed, and its "
        "people go to the next lowest-cost safe shelter(s) with space.");
    cout << "  Routes from Girls Hostel before any allocation:\n";
    planner.showRoutesFromBuilding(GIRLS_HOSTEL);
    planner.allocateBuilding(BOYS_HOSTEL, true);
    planner.allocateBuilding(GIRLS_HOSTEL, true);
    planner.displayShelters();

    int hostelField = planner.findShelterIndexById(6);
    bool girlsSentToFull = false;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        if (node->data.buildingId == GIRLS_HOSTEL && node->data.shelterIndex == hostelField) girlsSentToFull = true;
    }
    bool passed = planner.shelters[hostelField].occupancy == planner.shelters[hostelField].capacity
                  && !girlsSentToFull && planner.graph.locations[GIRLS_HOSTEL].waiting == 0
                  && noShelterOverCapacity() && planner.checkConsistency(true);
    return scenarioResult(passed, "Hostel Field " + to_string(planner.shelters[hostelField].occupancy) + "/" +
                          to_string(planner.shelters[hostelField].capacity) +
                          "; no Girls Hostel group sent to it; all 300 placed elsewhere; no shelter over capacity.");
}

bool scenario3_NearestShelterUnsafe() {
    planner.loadDataset(true);
    scenarioHeader(3, "The nearest shelter is unsafe",
        "Auditorium Lawn is the nearest shelter for Student Cafeteria (cost 4) and Central Library (cost 3).",
        "Allocate Cafeteria; then mark Auditorium Lawn UNSAFE (gas drifting from the cafeteria leak); then allocate Central Library.",
        "Cafeteria group is moved out of the unsafe shelter automatically; Library skips the unsafe shelter with a "
        "printed reason; no group remains in an unsafe shelter.");
    planner.allocateBuilding(CAFETERIA, true);
    cout << "\n  >>> Auditorium Lawn declared UNSAFE\n";
    planner.changeShelterSafety(4, UNSAFE);
    planner.allocateBuilding(CENTRAL_LIBRARY, true);
    planner.displayShelters();

    int auditorium = planner.findShelterIndexById(4);
    bool anyInUnsafe = false;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        if (node->data.shelterIndex == auditorium) anyInUnsafe = true;
    }
    bool passed = !anyInUnsafe && planner.graph.locations[CAFETERIA].waiting == 0
                  && planner.graph.locations[CENTRAL_LIBRARY].waiting == 0
                  && planner.shelters[auditorium].occupancy == planner.shelters[auditorium].initialOccupancy
                  && allAllocationsSafe() && planner.checkConsistency(true);
    return scenarioResult(passed, "no allocation points to Auditorium Lawn; Cafeteria and Library fully placed in safe shelters.");
}

bool scenario4_MultiplePriorities() {
    planner.loadDataset(true);
    scenarioHeader(4, "Multiple incidents with different priorities",
        "10 waiting incidents, severity 2-5, population 8-350, received t=1..25, clock t=30.",
        "Show heap; register a new gas leak that ties with #107; update #109 (more people trapped); "
        "advance clock 10 min (heap rebuild); extract every incident.",
        "Extraction order never increases in priority; the tie is broken by higher severity (new incident before #107); "
        "heap property holds after every operation.");
    displayPriorityBreakdown();
    planner.displayHeap();
    bool heapValid = planner.waitingQueue.isValidHeap();

    cout << "\n  >>> Register: Gas leak, severity 4, 80 people, Engineering Block A\n";
    int newId = planner.registerIncident(GAS_LEAK, 4, 80, ENGINEERING_A);
    heapValid = heapValid && planner.waitingQueue.isValidHeap();
    cout << "  >>> Update #109: 120 people now trapped\n";
    planner.updateIncident(109, 3, 120);
    heapValid = heapValid && planner.waitingQueue.isValidHeap();
    cout << "  >>> Advance clock by 10 minutes\n";
    planner.advanceClock(10);
    heapValid = heapValid && planner.waitingQueue.isValidHeap();
    displayPriorityBreakdown();
    planner.displayHeap();

    cout << "\n  Extracting all incidents (demonstration only - the scenario reloads the data afterwards):\n";
    Incident* previous = nullptr;
    bool ordered = true;
    int position = 0, newPosition = -1, position107 = -1;
    while (!planner.waitingQueue.isEmpty()) {
        Incident* inc = planner.waitingQueue.extractMax();
        position++;
        cout << "   " << setw(2) << position << ". #" << inc->id << "  priority " << setw(3) << inc->priority
             << "  severity " << inc->severity << "  received t=" << inc->timeReceived << "  "
             << INCIDENT_TYPE_NAMES[inc->type] << " at " << planner.locName(inc->locationId) << "\n";
        if (previous != nullptr && hasHigherPriority(inc, previous)) ordered = false;
        if (inc->id == newId) newPosition = position;
        if (inc->id == 107) position107 = position;
        previous = inc;
    }
    bool tieBroken = newPosition != -1 && position107 != -1 && newPosition < position107;
    bool passed = heapValid && ordered && tieBroken && position == 11;
    planner.loadDataset(true);
    return scenarioResult(passed, string("heap valid after insert/update/rebuild: ") + (heapValid ? "yes" : "no") +
                          "; extraction order non-increasing: " + (ordered ? "yes" : "no") +
                          "; new incident (#" + to_string(newId) + ") extracted before #107: " + (tieBroken ? "yes" : "no"));
}

bool scenario5_InsufficientResources() {
    planner.loadDataset(true);
    scenarioHeader(5, "Insufficient rescue resources",
        "6 available resources, 10 waiting incidents.",
        "Dispatch all possible; try one more dispatch; complete incident #101; dispatch again.",
        "6 highest-priority incidents get one resource each; 4 stay WAITING in the heap with an 'insufficient resources' "
        "message; after a task completes, the freed resource takes the next highest-priority incident.");
    int dispatched = planner.dispatchAllPossible();
    cout << "\n  >>> One more dispatch attempt:\n";
    bool refused = !planner.dispatchNextIncident();
    int stillWaiting = planner.waitingQueue.size();

    int minDispatched = INF, maxWaiting = -1;
    for (IncidentNode* node = planner.incidents.getHead(); node != nullptr; node = node->next) {
        if (node->data.status == DISPATCHED && node->data.priority < minDispatched) minDispatched = node->data.priority;
        if (node->data.status == WAITING && node->data.priority > maxWaiting) maxWaiting = node->data.priority;
    }
    planner.reportTasksByTravelCost();

    Incident* nextInLine = planner.waitingQueue.peek();
    cout << "\n  >>> Completing incident #101, then dispatching again (next in line: #" << nextInLine->id << ")\n";
    planner.completeTask(101);
    bool reDispatched = planner.dispatchNextIncident();
    bool nextServed = nextInLine->status == DISPATCHED;
    planner.displayResources();

    bool passed = dispatched == planner.numResources && refused && stillWaiting == 4 && minDispatched >= maxWaiting
                  && reDispatched && nextServed && planner.checkConsistency(true);
    return scenarioResult(passed, to_string(dispatched) + " dispatched, " + to_string(stillWaiting) +
                          " left waiting; lowest dispatched priority " + to_string(minDispatched) +
                          " >= highest waiting priority " + to_string(maxWaiting) +
                          "; freed resource took the next incident.");
}

bool scenario6_DisconnectedLocations() {
    planner.loadDataset(true);
    scenarioHeader(6, "Some locations become disconnected",
        "All locations connected. Maintenance Workshop has 40 workers and incident #110 (chemical spill).",
        "Block both Workshop roads and the two links joining the hostel area to the main campus; escalate #110 to "
        "severity 5; run BFS, disconnected-zone report, allocate the Workshop, dispatch all; then remove one blockage.",
        "BFS from Main Gate cannot reach the hostel area or the Workshop; only the Workshop is cut off from every safe "
        "shelter (the hostel area still has Hostel Field); its 40 people are unserved with a reason; #110 stays WAITING "
        "while other incidents are dispatched; removing a blockage reconnects the Workshop.");
    planner.changeRoadStatus(WORKSHOP, EAST_GATE, BLOCKED, true);
    planner.changeRoadStatus(WORKSHOP, BOYS_HOSTEL, BLOCKED, true);
    planner.changeRoadStatus(EAST_GATE, CENTRAL_PLAZA, BLOCKED, true);
    planner.changeRoadStatus(GIRLS_HOSTEL, RING_ROAD_SOUTH, BLOCKED, true);

    planner.runBFS(MAIN_GATE);
    int order[MAX_NODES], level[MAX_NODES];
    planner.graph.bfs(MAIN_GATE, order, level);
    planner.showDisconnectedAndUnserved();
    bool disconnected[MAX_NODES];
    planner.findDisconnectedLocations(disconnected);

    int allocated = planner.allocateBuilding(WORKSHOP, true);
    planner.updateIncident(110, 5, 20);
    planner.dispatchAllPossible();
    Incident* chemical = planner.incidentIndex.search(110);

    cout << "\n  >>> Removing blockage Maintenance Workshop <-> East Gate\n";
    planner.changeRoadStatus(WORKSHOP, EAST_GATE, OPEN, true);
    bool afterRepair[MAX_NODES];
    planner.findDisconnectedLocations(afterRepair);
    planner.allocateBuilding(WORKSHOP, true);

    bool passed = level[WORKSHOP] == -1 && level[HOSTEL_FIELD] == -1 && disconnected[WORKSHOP]
                  && !disconnected[HOSTEL_FIELD] && !disconnected[BOYS_HOSTEL] && allocated == 0
                  && chemical->status == WAITING && !afterRepair[WORKSHOP]
                  && planner.graph.locations[WORKSHOP].waiting == 0 && planner.checkConsistency(true);
    return scenarioResult(passed, "Workshop unreachable and reported disconnected; hostels reachable from Hostel Field; "
                          "0 allocated while cut off; #110 kept WAITING; reconnected and evacuated after repair.");
}

bool scenario7_ChangesWhileRunning() {
    planner.loadDataset(true);
    scenarioHeader(7, "Road and shelter updates while the program is running",
        "Emergency dataset; all buildings allocated (highest risk first) and resources dispatched.",
        "(a) raise Hostel Field capacity 350 -> 450 and allocate unserved people again; (b) mark the busiest evacuation "
        "link HAZARDOUS; (c) undo (top of stack = road change); (d) undo again (capacity change).",
        "(a) new space is used, no shelter exceeds capacity; (b) affected allocations are re-routed so no route uses the "
        "hazardous link; (c) link status restored (LIFO); (d) refused because occupancy is now above the old capacity.");
    planner.allocateAllBuildings(false);
    planner.dispatchAllPossible();
    int unservedBefore = planner.totalWaitingEvacuees();
    cout << "  People unserved after the first allocation: " << unservedBefore << "\n";

    cout << "\n  >>> (a) Temporary tents: Hostel Field capacity 350 -> 450\n";
    bool capacityChanged = planner.changeShelterCapacity(6, 450, true);
    planner.allocateAllBuildings(true);
    int unservedAfter = planner.totalWaitingEvacuees();
    int expectedAfter = unservedBefore >= 100 ? unservedBefore - 100 : 0;

    int busyU = -1, busyV = -1, maxLoad = 0;
    for (int u = 0; u < planner.graph.numLocations; u++) {
        for (int v = u + 1; v < planner.graph.numLocations; v++) {
            if (planner.graph.adj[u][v].exists && planner.graph.adj[u][v].load > maxLoad) {
                maxLoad = planner.graph.adj[u][v].load;
                busyU = u;
                busyV = v;
            }
        }
    }
    int oldStatus = planner.graph.adj[busyU][busyV].status;
    cout << "\n  >>> (b) Busiest link " << planner.locName(busyU) << " <-> " << planner.locName(busyV)
         << " (load " << maxLoad << ") becomes HAZARDOUS\n";
    planner.changeRoadStatus(busyU, busyV, HAZARDOUS, true);
    bool hazardAvoided = true;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        if (planner.graph.routeUsesEdge(node->data.path, node->data.pathLength, busyU, busyV)) hazardAvoided = false;
    }
    bool consistentAfterChange = planner.checkConsistency(true);
    planner.reportBottlenecks();

    cout << "\n  >>> (c) Undo\n";
    planner.undoStack.print();
    bool roadUndone = planner.undoLastUpdate() && planner.graph.adj[busyU][busyV].status == oldStatus;
    cout << "\n  >>> (d) Undo again\n";
    bool capacityUndoRefused = !planner.undoLastUpdate() && planner.shelters[planner.findShelterIndexById(6)].capacity == 450;

    bool passed = capacityChanged && unservedAfter == expectedAfter && hazardAvoided && allAllocationsSafe()
                  && consistentAfterChange && roadUndone && capacityUndoRefused && noShelterOverCapacity()
                  && planner.checkConsistency(true);
    return scenarioResult(passed, "unserved " + to_string(unservedBefore) + " -> " + to_string(unservedAfter) +
                          "; no route uses the hazardous link; road undo restored " + ROAD_STATUS_NAMES[oldStatus] +
                          "; capacity undo correctly refused; records consistent.");
}

void expectRejected(const string& description, bool accepted, int& rejected, int& attempts) {
    attempts++;
    if (!accepted) rejected++;
    cout << "   -> " << description << ": " << (accepted ? "ACCEPTED (unexpected!)" : "rejected as expected") << "\n\n";
}

bool scenario8_InvalidInput() {
    planner.loadDataset(true);
    scenarioHeader(8, "Invalid input is rejected",
        "Emergency dataset, nothing allocated or dispatched.",
        "Call the real program functions with 16 invalid inputs/operations.",
        "Every one is rejected with a message, and no record changes.");
    int rejected = 0, attempts = 0, value;
    string badTexts[] = { "abc", "12x", "", "3.5", "99999999999" };
    for (int i = 0; i < 5; i++) {
        cout << "  Menu input \"" << badTexts[i] << "\"\n";
        expectRejected("parseIntStrict", parseIntStrict(badTexts[i], value), rejected, attempts);
    }
    expectRejected("road to location 99", planner.changeRoadStatus(MAIN_GATE, 99, BLOCKED, true), rejected, attempts);
    expectRejected("road that does not exist", planner.changeRoadStatus(MAIN_GATE, ENGINEERING_A, BLOCKED, true), rejected, attempts);
    expectRejected("road status code 7", planner.changeRoadStatus(MAIN_GATE, PARKING_ROAD, 7, true), rejected, attempts);
    expectRejected("negative shelter capacity", planner.changeShelterCapacity(1, -50, true), rejected, attempts);
    expectRejected("capacity below occupancy", planner.changeShelterCapacity(1, 50, true), rejected, attempts);
    expectRejected("severity 9", planner.registerIncident(FIRE, 9, 10, CAFETERIA) != -1, rejected, attempts);
    expectRejected("incident at location 500", planner.registerIncident(FIRE, 3, 10, 500) != -1, rejected, attempts);
    expectRejected("duplicate incident ID 101", planner.addIncidentRecord(101, FIRE, 3, 10, 30, CAFETERIA, true), rejected, attempts);
    expectRejected("complete a task that was never dispatched", planner.completeTask(105), rejected, attempts);
    expectRejected("allocate evacuees from a shelter node", planner.allocateBuilding(SPORTS_GROUND, true) >= 0, rejected, attempts);
    expectRejected("cancel allocation #12345", planner.cancelAllocation(12345, true), rejected, attempts);

    bool unchanged = planner.undoStack.isEmpty() && planner.incidents.size() == 10 && planner.allocations.size() == 0
                     && planner.waitingQueue.size() == 10 && planner.graph.adj[MAIN_GATE][PARKING_ROAD].status == OPEN;
    bool passed = rejected == attempts && attempts == 16 && unchanged && planner.checkConsistency(true);
    return scenarioResult(passed, to_string(rejected) + "/" + to_string(attempts) + " invalid operations rejected; "
                          "undo stack, incidents, allocations and roads unchanged.");
}

bool scenario9_CapacityNeverExceeded() {
    planner.loadDataset(true);
    scenarioHeader(9, "Shelter capacity is never exceeded",
        "2,700 people in 12 buildings, but only 2,320 free shelter places (6 shelters, total capacity 2,400, 80 already used).",
        "Allocate every building; then try to over-fill a full shelter by revising an allocation and by lowering a capacity.",
        "Shelters fill to exactly 100% at most; the extra people are reported as unserved; both over-allocation "
        "attempts are rejected.");
    int totalPopulation = 0;
    for (int b = 0; b < planner.graph.numLocations; b++) {
        if (planner.graph.locations[b].type == BUILDING) totalPopulation += planner.graph.locations[b].population;
    }
    planner.allocateAllBuildings(true);
    planner.reportShelterUtilization();

    int allocatedPeople = 0;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        allocatedPeople += node->data.people;
    }
    int unserved = planner.totalWaitingEvacuees();

    // find an allocation into a FULL shelter whose building still has people waiting
    Allocation* target = nullptr;
    for (AllocationNode* node = planner.allocations.getHead(); node != nullptr; node = node->next) {
        const Shelter& s = planner.shelters[node->data.shelterIndex];
        if (s.occupancy == s.capacity && planner.graph.locations[node->data.buildingId].waiting > 0) {
            target = &node->data;
            break;
        }
    }
    bool reviseRejected = true;
    if (target != nullptr) {
        cout << "\n  >>> Try to add 10 more people to allocation #" << target->id << " (shelter is full)\n";
        reviseRejected = !planner.reviseAllocation(target->id, target->people + 10);
    }
    cout << "  >>> Try to lower Sports Complex Ground capacity below its occupancy\n";
    bool lowerRejected = !planner.changeShelterCapacity(1, planner.shelters[0].occupancy - 1, true);

    bool passed = noShelterOverCapacity() && allocatedPeople + unserved == totalPopulation && unserved > 0
                  && reviseRejected && target != nullptr && lowerRejected && planner.checkConsistency(true);
    return scenarioResult(passed, "allocated " + to_string(allocatedPeople) + " + unserved " + to_string(unserved) +
                          " = " + to_string(totalPopulation) + " people; every shelter <= 100%; both over-allocations rejected.");
}

bool scenario10_NoDoubleAssignment() {
    planner.loadDataset(true);
    scenarioHeader(10, "Resources are never double-assigned",
        "All 6 resources available, 10 waiting incidents.",
        "Manually dispatch Fire Truck Alpha (#201) to #101; try to give #201 to #102; try to give a second resource to #101; "
        "dispatch all; release #201; complete one task; dispatch again.",
        "Both double assignments are rejected; at every step each busy resource has exactly one incident and each "
        "dispatched incident exactly one resource.");
    bool first = planner.manualDispatch(101, 201);
    cout << "\n  >>> Same resource to a second incident:\n";
    bool secondResourceUse = planner.manualDispatch(102, 201);
    cout << "  >>> Second resource to the same incident:\n";
    bool secondIncidentUse = planner.manualDispatch(101, 203);
    bool consistent = planner.checkConsistency(true);

    cout << "\n  >>> Dispatch all possible\n";
    planner.dispatchAllPossible();
    consistent = consistent && planner.checkConsistency(true);
    cout << "\n  >>> Release #201 (recalled), then complete #102\n";
    planner.releaseResource(201);
    planner.completeTask(102);
    consistent = consistent && planner.checkConsistency(true);
    cout << "\n  >>> Dispatch again\n";
    planner.dispatchAllPossible();
    planner.displayResources();
    consistent = consistent && planner.checkConsistency(true);

    bool passed = first && !secondResourceUse && !secondIncidentUse && consistent;
    return scenarioResult(passed, "first dispatch accepted, both double assignments rejected, "
                          "resource-incident links one-to-one after every step.");
}

void runAllScenarios() {
    bool results[10];
    results[0] = scenario1_BlockedShortestRoute();
    results[1] = scenario2_NearestShelterFull();
    results[2] = scenario3_NearestShelterUnsafe();
    results[3] = scenario4_MultiplePriorities();
    results[4] = scenario5_InsufficientResources();
    results[5] = scenario6_DisconnectedLocations();
    results[6] = scenario7_ChangesWhileRunning();
    results[7] = scenario8_InvalidInput();
    results[8] = scenario9_CapacityNeverExceeded();
    results[9] = scenario10_NoDoubleAssignment();

    string titles[10] = { "Previously shortest route becomes blocked", "Nearest shelter is full",
                          "Nearest shelter is unsafe", "Multiple incidents with different priorities",
                          "Insufficient rescue resources", "Some locations become disconnected",
                          "Road/shelter update while running", "Invalid input is rejected",
                          "Shelter capacity never exceeded", "Resources never double-assigned" };
    printTitle("SCENARIO SUMMARY");
    int passed = 0;
    for (int i = 0; i < 10; i++) {
        cout << "  " << right << setw(2) << i + 1 << ". " << left << setw(48) << titles[i] << right
             << (results[i] ? "PASS" : "FAIL") << "\n";
        if (results[i]) passed++;
    }
    cout << "  " << passed << " of 10 scenarios passed.\n";
    planner.loadDataset(true);
    cout << "  (Emergency dataset reloaded for normal use.)\n";
}

// =====================================================================================
// SECTION 14: PERFORMANCE TESTS (std::chrono)
// =====================================================================================

typedef chrono::steady_clock Clock;
long long perfSink = 0;    // results are added here so the compiler cannot skip the work

double microsecondsSince(Clock::time_point start) {
    return chrono::duration<double, micro>(Clock::now() - start).count();
}

void buildRandomGraph(CampusGraph* g, int n, unsigned int seed) {
    g->clear();
    srand(seed);
    for (int i = 0; i < n; i++) g->addLocation("Node " + to_string(i), JUNCTION, 0);
    for (int i = 0; i + 1 < n; i++) g->addConnection(i, i + 1, 1 + rand() % 20, 100, OPEN);   // keeps it connected
    int added = 0, attempts = 0;
    while (added < n && attempts < 50 * n) {                                                 // about 2n edges in total
        attempts++;
        int u = rand() % n, v = rand() % n;
        if (g->addConnection(u, v, 1 + rand() % 20, 100, OPEN)) added++;
    }
}

void timeGraph(const CampusGraph* g, const string& label, int repetitions) {
    int n = g->numLocations;
    int order[MAX_NODES], level[MAX_NODES], dist[MAX_NODES], prev[MAX_NODES], path[MAX_NODES], componentOf[MAX_NODES];
    int length;

    Clock::time_point start = Clock::now();
    for (int r = 0; r < repetitions; r++) perfSink += g->bfs(r % n, order, level);
    double bfsTime = microsecondsSince(start) / repetitions;

    start = Clock::now();
    for (int r = 0; r < repetitions; r++) perfSink += g->dfs(r % n, order);
    double dfsTime = microsecondsSince(start) / repetitions;

    start = Clock::now();
    for (int r = 0; r < repetitions; r++) {
        g->dijkstra(r % n, dist, prev);
        perfSink += dist[(r + n / 2) % n];
    }
    double dijkstraTime = microsecondsSince(start) / repetitions;

    start = Clock::now();
    for (int r = 0; r < repetitions; r++) {
        int source = r % n, dest = (r + n / 2) % n;
        g->dijkstra(source, dist, prev);
        g->buildPath(prev, source, dest, path, length);
        perfSink += g->calculateRouteCost(path, length);
    }
    double routeTime = microsecondsSince(start) / repetitions;

    start = Clock::now();
    for (int r = 0; r < repetitions; r++) perfSink += g->countComponents(componentOf);
    double componentTime = microsecondsSince(start) / repetitions;

    cout << "  " << left << setw(22) << label << right << setw(6) << n << setw(7) << g->numEdges
         << fixed << setprecision(2) << setw(11) << bfsTime << setw(11) << dfsTime << setw(13) << dijkstraTime
         << setw(15) << routeTime << setw(13) << componentTime << "\n";
    cout.unsetf(ios::fixed);
}

void shuffle(int values[], int n) {
    for (int i = n - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        int temp = values[i];
        values[i] = values[j];
        values[j] = temp;
    }
}

void timeHeap(int n) {
    Incident* items = new Incident[n];
    for (int i = 0; i < n; i++) {
        items[i].id = i + 1;
        items[i].priority = rand() % 1000;
        items[i].severity = 1 + rand() % 5;
        items[i].timeReceived = rand() % 100;
    }
    IncidentMaxHeap* heap = new IncidentMaxHeap;

    Clock::time_point start = Clock::now();
    for (int i = 0; i < n; i++) heap->insert(&items[i]);
    double insertTime = microsecondsSince(start);

    bool sorted = true;
    Incident* previous = nullptr;
    start = Clock::now();
    while (!heap->isEmpty()) {
        Incident* top = heap->extractMax();
        if (previous != nullptr && hasHigherPriority(top, previous)) sorted = false;
        previous = top;
    }
    double extractTime = microsecondsSince(start);

    for (int i = 0; i < n; i++) heap->insert(&items[i]);
    for (int i = 0; i < n; i++) items[i].priority = rand() % 1000;   // many priorities change at once
    start = Clock::now();
    heap->rebuild();
    double rebuildTime = microsecondsSince(start);
    bool valid = heap->isValidHeap();

    cout << "  " << setw(7) << n << fixed << setprecision(1) << setw(15) << insertTime << setw(15) << extractTime
         << setw(13) << rebuildTime << setw(13) << (insertTime * 1000.0 / n) << setw(14) << (extractTime * 1000.0 / n)
         << "   " << (sorted && valid ? "correct" : "ERROR") << "\n";
    cout.unsetf(ios::fixed);
    delete heap;
    delete[] items;
}

void timeAVL(int n) {
    int* keys = new int[n];
    for (int i = 0; i < n; i++) keys[i] = i + 1;
    shuffle(keys, n);
    IncidentAVL tree;

    Clock::time_point start = Clock::now();
    for (int i = 0; i < n; i++) tree.insert(keys[i], nullptr);
    double insertTime = microsecondsSince(start);
    int height = tree.getHeight();
    bool valid = tree.isValidAVL();

    shuffle(keys, n);
    start = Clock::now();
    for (int i = 0; i < n; i++) if (tree.findNode(keys[i]) != nullptr) perfSink++;
    double searchTime = microsecondsSince(start);

    shuffle(keys, n);
    start = Clock::now();
    for (int i = 0; i < n; i++) tree.remove(keys[i]);
    double deleteTime = microsecondsSince(start);

    cout << "  " << setw(7) << n << fixed << setprecision(1) << setw(14) << insertTime << setw(14) << searchTime
         << setw(14) << deleteTime << setw(12) << (insertTime * 1000.0 / n) << setw(12) << (searchTime * 1000.0 / n)
         << setw(9) << height << "   " << (valid && tree.size() == 0 ? "correct" : "ERROR") << "\n";
    cout.unsetf(ios::fixed);
    delete[] keys;
}

void timeLinkedList(int n) {
    int* ids = new int[n];
    for (int i = 0; i < n; i++) ids[i] = i + 1;
    IncidentList list;
    Incident record;
    record.priority = 0;

    Clock::time_point start = Clock::now();
    for (int i = 0; i < n; i++) {
        record.id = ids[i];
        list.insertAtEnd(record);
    }
    double insertTime = microsecondsSince(start);

    start = Clock::now();
    for (IncidentNode* node = list.getHead(); node != nullptr; node = node->next) perfSink += node->data.id;
    double traverseTime = microsecondsSince(start);

    shuffle(ids, n);
    int searches = n / 10;
    start = Clock::now();
    for (int i = 0; i < searches; i++) if (list.findById(ids[i]) != nullptr) perfSink++;
    double searchTime = microsecondsSince(start);

    shuffle(ids, n);
    start = Clock::now();
    for (int i = 0; i < n; i++) list.removeById(ids[i]);
    double deleteTime = microsecondsSince(start);

    cout << "  " << setw(7) << n << fixed << setprecision(1) << setw(14) << insertTime << setw(14) << traverseTime
         << setw(18) << (searchTime * 1000.0 / searches) << setw(16) << deleteTime << "   "
         << (list.size() == 0 ? "correct" : "ERROR") << "\n";
    cout.unsetf(ios::fixed);
    delete[] ids;
}

void timeSorting(int n, bool presorted) {
    ReportItem* original = new ReportItem[n];
    for (int i = 0; i < n; i++) {
        original[i].ref = i;
        original[i].key1 = presorted ? (n - i) : rand() % 100000;
        original[i].key2 = 0;
        original[i].key3 = i;
    }
    ReportItem* a = new ReportItem[n];
    ReportItem* b = new ReportItem[n];
    for (int i = 0; i < n; i++) a[i] = b[i] = original[i];

    sortComparisons = 0;
    Clock::time_point start = Clock::now();
    insertionSort(a, n, true);
    double insertionTime = microsecondsSince(start);
    long long insertionComparisons = sortComparisons;

    sortComparisons = 0;
    start = Clock::now();
    mergeSort(b, n, true);
    double mergeTime = microsecondsSince(start);
    long long mergeComparisons = sortComparisons;

    bool same = true;
    for (int i = 0; i < n; i++) if (a[i].ref != b[i].ref) same = false;

    cout << "  " << setw(7) << n << "  " << left << setw(10) << (presorted ? "sorted" : "random") << right
         << fixed << setprecision(1) << setw(15) << insertionTime << setw(14) << mergeTime
         << setw(16) << insertionComparisons << setw(14) << mergeComparisons << "   " << (same ? "same order" : "ERROR") << "\n";
    cout.unsetf(ios::fixed);
    delete[] original;
    delete[] a;
    delete[] b;
}

void runPerformanceTests() {
    printTitle("PERFORMANCE TESTS (measured on this machine with std::chrono::steady_clock)");
    cout << "  Times depend on CPU and compiler flags; compare growth between sizes, not absolute values.\n";

    cout << "\n  [1] Graph algorithms on the adjacency matrix - average microseconds per call\n";
    cout << "  " << left << setw(22) << "Graph" << right << setw(6) << "V" << setw(7) << "E" << setw(11) << "BFS"
         << setw(11) << "DFS" << setw(13) << "Dijkstra" << setw(15) << "Dijkstra+path" << setw(13) << "Components" << "\n  ";
    printLine('-', 96);
    planner.loadDataset(true);
    timeGraph(&planner.graph, "Campus dataset", 2000);
    CampusGraph* g = new CampusGraph;
    buildRandomGraph(g, 100, 7);
    timeGraph(g, "Random graph", 500);
    buildRandomGraph(g, 400, 7);
    timeGraph(g, "Random graph", 50);
    delete g;

    srand(2026);
    cout << "\n  [2] Binary max heap - total microseconds for n operations\n";
    cout << "  " << setw(7) << "n" << setw(15) << "n inserts" << setw(15) << "n extracts" << setw(13) << "rebuild"
         << setw(13) << "ns/insert" << setw(14) << "ns/extract" << "   check\n  ";
    printLine('-', 84);
    timeHeap(1000);
    timeHeap(10000);

    cout << "\n  [3] AVL tree - total microseconds for n operations\n";
    cout << "  " << setw(7) << "n" << setw(14) << "n inserts" << setw(14) << "n searches" << setw(14) << "n deletes"
         << setw(12) << "ns/insert" << setw(12) << "ns/search" << setw(9) << "height" << "   check\n  ";
    printLine('-', 88);
    timeAVL(1000);
    timeAVL(10000);

    cout << "\n  [4] Singly linked list - microseconds\n";
    cout << "  " << setw(7) << "n" << setw(14) << "n inserts" << setw(14) << "traverse" << setw(18) << "ns/search by ID"
         << setw(16) << "n deletes(ID)" << "   check\n  ";
    printLine('-', 80);
    timeLinkedList(1000);
    timeLinkedList(10000);

    cout << "\n  [5] Sorting - microseconds and number of comparisons\n";
    cout << "  " << setw(7) << "n" << "  " << left << setw(10) << "input" << right << setw(15) << "insertion us"
         << setw(14) << "merge us" << setw(16) << "insertion cmp" << setw(14) << "merge cmp" << "   check\n  ";
    printLine('-', 90);
    timeSorting(1000, false);
    timeSorting(5000, false);
    timeSorting(10000, false);
    timeSorting(10000, true);

    cout << "\n  (checksum " << perfSink % 1000 << ")\n";
}

// =====================================================================================
// SECTION 15: MAIN MENU
// =====================================================================================

void printMainMenu() {
    cout << "\n";
    printLine('=', 90);
    cout << "  CAMPUS EMERGENCY EVACUATION & RESCUE RESOURCE PLANNER   ["
         << (planner.emergencyMode ? "EMERGENCY" : "NORMAL") << " scenario]\n"
         << "  Clock t=" << planner.currentTime << " min | waiting incidents " << planner.waitingQueue.size()
         << " | resources free " << planner.countAvailableResources() << "/" << planner.numResources
         << " | people waiting " << planner.totalWaitingEvacuees() << " | undo stack " << planner.undoStack.size() << "\n";
    printLine('=', 90);
    cout << "   1. Display campus network              10. Modify shelter capacity / safety\n"
         << "   2. Run BFS and DFS                     11. View and modify records\n"
         << "   3. Find evacuation routes              12. Undo a supported update\n"
         << "   4. Allocate evacuees to shelters       13. Generate sorted reports\n"
         << "   5. Register an emergency               14. View disconnected zones and unserved evacuees\n"
         << "   6. View and prioritise incidents       15. Exit\n"
         << "   7. Dispatch rescue resources           16. DEMO: run the 10 mandatory test scenarios\n"
         << "   8. Complete rescue tasks               17. Run performance tests\n"
         << "   9. Update road conditions              18. Reload dataset (emergency / normal)\n";
}

int main(int argc, char* argv[]) {
    planner.loadDataset(true);

    if (argc > 1) {                          // non-interactive modes: --demo, --perf
        string mode = argv[1];
        if (mode == "--demo") {
            runAllScenarios();
            return 0;
        }
        if (mode == "--perf") {
            runPerformanceTests();
            return 0;
        }
        cout << "Unknown option. Use --demo, --perf or no option for the menu.\n";
        return 1;
    }

    while (true) {
        printMainMenu();
        int choice = readInt("  Select option (1-18): ", 1, 18);
        switch (choice) {
            case 1:  menuDisplayNetwork(); break;
            case 2:  menuTraversals(); break;
            case 3:  menuRoutes(); break;
            case 4:  menuAllocation(); break;
            case 5:  menuRegisterIncident(); break;
            case 6:  menuIncidents(); break;
            case 7:  menuDispatch(); break;
            case 8:  menuComplete(); break;
            case 9:  menuRoads(); break;
            case 10: menuShelters(); break;
            case 11: menuRecords(); break;
            case 12: menuUndo(); break;
            case 13: menuReports(); break;
            case 14: planner.showDisconnectedAndUnserved(); break;
            case 15:
                cout << "  Exiting. Stay safe!\n";
                return 0;
            case 16: runAllScenarios(); break;
            case 17:
                runPerformanceTests();
                planner.loadDataset(true);
                cout << "  (Emergency dataset reloaded.)\n";
                break;
            case 18: {
                int mode = readInt("  1 = emergency scenario, 2 = normal day (all roads open, no incidents): ", 1, 2);
                planner.loadDataset(mode == 1);
                cout << "  Dataset reloaded.\n";
                break;
            }
        }
    }
}
