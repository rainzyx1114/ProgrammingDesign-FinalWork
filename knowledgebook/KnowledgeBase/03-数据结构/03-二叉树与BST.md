# 二叉树与 BST

## 术语

```cpp
struct TreeNode {
    int val;
    TreeNode *left, *right;
};
```

- 深度：从根到该结点的边数（根深度 0）。
- 高度：从该结点到最深叶子的边数。
- 满二叉树：每层都填满，n = 2^(h+1) − 1。
- 完全二叉树：除最后一层外填满，最后一层从左往右连续——**堆就是它**。

## 四种遍历

```cpp
void pre(TreeNode *r){ if(!r) return; visit(r); pre(r->left); pre(r->right); }
void in (TreeNode *r){ if(!r) return; in(r->left);  visit(r); in(r->right);  }
void post(TreeNode *r){if(!r) return; post(r->left);post(r->right);visit(r); }
```

层序（BFS）用队列，不用递归：

```cpp
std::queue<TreeNode*> q; q.push(root);
while (!q.empty()) {
    auto *n = q.front(); q.pop(); visit(n);
    if (n->left)  q.push(n->left);
    if (n->right) q.push(n->right);
}
```

四种都是 O(n) 时间、O(h) 空间（递归栈或队列宽度）。

## BST 的性质

**中序遍历严格递增**。这是 BST 的全部定义，插入/查找/删除都靠它。

```cpp
TreeNode* insert(TreeNode *r, int x) {
    if (!r) return new TreeNode{x, nullptr, nullptr};
    if (x < r->val) r->left  = insert(r->left, x);
    else if (x > r->val) r->right = insert(r->right, x);
    return r;      // 相等时不插，避免重复键
}
```

查找/插入/删除：平均 O(log n)，**最坏 O(n)**。
按升序插入 1,2,3,…,n 会退化成一条右斜链——这时 BST 就是链表。

## 删除的三种情况

1. 叶子：直接删。
2. 只有一个孩子：用孩子顶替。
3. 两个孩子：找右子树最小结点（中序后继），把它的值搬过来，
   再递归删除那个后继结点（它至多一个右孩子，回到情况 1/2）。

## 平衡

AVL / 红黑树通过旋转把高度维持在 O(log n)。
`std::map` / `std::set` 是红黑树，所以它们的有序操作是**保证** O(log n)，
而 `unordered_*` 是**平均** O(1)。

## 在本平台里怎么看

`examples/python/bst_insert.py` 与 `examples/cpp/bst_insert.cpp`：
结构推断看到 `left`/`right` 字段判定为树，用 tidy 布局
（叶计数器分配 x、深度决定 y、父结点居中于子结点，O(n)）。
逐步插入时新结点淡入、连线生长。

注意本平台不做 contour threading，所以极度偏斜的树会比最优布局更宽——
这是为了 O(n) 与实现可靠性做的取舍，写在 `docs/design-tradeoffs.md`。