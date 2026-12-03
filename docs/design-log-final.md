# Final Project Design Log
**Author:** Xander Hong · **P2 code used:** My own · **P3 code used:** My own
**Tools used:** Claude AI: Used to breakdown design specification into a personalized schedule with checkpoints to checkoff. Used to explain background information behind different sections of the design (LRU, Heap, BST, DFS, etc.). Used to explain the logic behind class functions and helper functions. Used to debug and help verify code. Helped deepen understanding for the design log.


## 1. LRU cache: why get and put are O(1)
The LRU cache combines two structures that point at the same nodes: an unordered_map from key to node for O(1) lookup, and a doubly linked list that records recency order. A get() hit does one hash lookup, counts the hit, and moves the node to the front with six pointer writes: (1) prev->next = next, (2) next->prev = prev, (3) node->prev = nullptr, (4) node->next = head, (5) head->prev = node, (6) head = node. An evicting put() makes five: (1) tail = victim->prev, (2) tail->next = nullptr, (3) new->next = head, (4) head->prev = new, (5) head = new, plus a constant number of hash operations, one delete and one new. These counts don’t depend on how many entries the cache holds, so both operations are O(1).

## 2. Heap and top_k
top_k() returns the k largest items, largest first, without sorting the whole list. It keeps a min-heap of at most k items, with the smallest kept item on top. Each of the n items costs one comparison with the top and at most one pop and one push, each O(log k), so the total is O(n log k) instead of the O(n log n) of a full sort. On 100,000 random integers (k = 10, no ASan, one run), top_k took 0.110 ms and std::sort took 4.789 ms, about 44× faster.


## 3. BST height
In a BST, smaller ids go left and larger ids go right, so find() costs O(height): O(log n) when the tree is balanced. Memory ids arrive in increasing order, so each new id becomes the right child of the previous one, and the tree degenerates into a linked list where find() is O(n). Inserting ids 1–1000 in order gave a height of 1000; inserting them shuffled gave 22 (the minimum possible is 10). A self-balancing tree such as an AVL tree, which rotates nodes after inserts and removes, would keep the height near log n.

## 4. Three colors in DFS
The graph that a DFS is carried out on is made from a combination of skills/nodes with requirements (each requirement is an edge). The diamond is a graph with four relationships (1) a>b “a requires b”, (2) a>c “a requires c”, (3) b>d “b requires d”, (4) c>d “c requires d”. Each skill has three states: “not-visited” (white), “started-visiting” (gray), and “finished” (black). Each skill becomes “finished” only when all of its requirements are “finished”. The DFS finishes ‘d’ while exploring ‘b’ because ‘d’ has no requirements of its own. This is why a 3-state system is vital: when ‘c’ later reaches ‘d’, if the DFS was only a two-state DFS, it would only know “visited”, so it would report a false cycle. Since the DFS is a 3-state system though, an edge to a black node is just a second route and is skipped, and only an edge to a gray node, one still on the current path, is a real cycle. A skill is added to the load order when it finishes. That explains why the order comes out d, b, c, a.

## 5. Inverted index vs. linear scan
The index and the linear scan both rank skills by how many query words they contain. The linear scan re-tokenizes every document on every query, so its cost grows with the whole collection. The index only walks the posting lists of the query’s words, so its cost grows with the number of documents that contain those words.

| documents | index (ms/query) | linear (ms/query) | speedup multiplier |
|---|---|---|---|
| 100 | 0.0280312 | 2.93416 | 104.675x |
| 1,000 | 0.0751386 | 32.3141 | 430.06x |
| 5,000 | 0.275699 | 148.906 | 540.106x |

Growing the collection 50× made the linear scan about 51× slower (O(n)), but the index only about 10× slower. Posting lists still grow here because the test uses a fixed 500-word vocabulary; with real descriptions they would stay short. These times were measured under ASan, which inflates absolute times but not the trends.


## 6. Threat model
Patterns blocks command chaining and injection (;, |, &, `, $(), redirection (>, <), rm -rf and sudo. The allowlist denies every program not explicitly listed. Confirm asks a human before running powerful tools (git, make, g++, python3), and the rate limit caps a runaway agent at 5 commands a minute. However, allowlisting python3 effectively allows arbitrary code: a script passes every pattern, because the chain only sees the command line, not what the program does. Reading isn’t restricted either, so cat ~/.ssh/id_rsa passes every policy.

## 7. What I would design differently
My first BST remove tracked the parent pointer by hand, which caused an uninitialized temp, a broken root case and a lost subtree. Rewriting it recursively, with each call returning the new subtree root for the parent to store, made the root an ordinary case and reduced the two-children case to “copy the successor, then remove it from the right subtree.” In hindsight, I should have chosen the structure that removes special cases instead of patching each one.