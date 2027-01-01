---
错误类型：Python
关联知识点：04-递归与调用栈
创建时间：2026-12-30
---

# RecursionError 递归超过深度上限

## 现象

```
RecursionError: maximum recursion depth exceeded
```

调用栈面板里同一个函数名重复上百层。本平台的帧深守卫（200 层）
通常会更早停下并给出 `StepLimit` 诊断，保留部分轨迹。

## 出错代码

```python
def fact(n):
    return n * fact(n - 1)      # 没有基例
fact(5)
```

```python
def dfs(node):
    if node is None: return
    dfs(node.left)
    dfs(node.right)
# 若树里有环（left/right 指回祖先），也会无限递归
```

```python
def f(n):
    return f(n)      # 规模没有变小
```

## 原因

三种情况：缺基例、规模不变小、数据结构有环。
Python 默认递归上限约 1000（`sys.getrecursionlimit()`），
这是解释器的保护，不是物理栈耗尽。

## 修正

```python
def fact(n):
    if n <= 1:        # 基例
        return 1
    return n * fact(n - 1)
```

深递归改迭代或显式栈：

```python
def dfs(root):
    stack = [root]
    seen = set()
    while stack:
        node = stack.pop()
        if node is None or id(node) in seen: continue
        seen.add(id(node))          # 有环时必须判重
        visit(node)
        stack.append(node.right)
        stack.append(node.left)
```

**不要靠 `sys.setrecursionlimit(100000)` 解决**：它只是把保护关掉，
可能直接把进程搞崩。真正的修法是补基例或改迭代。

## 怎么在平台里定位

看调用栈面板：如果每层的参数值**没有变化**，就是规模没变小；
如果在某几个值之间循环，就是数据有环。
「数据结构」面板里能看到指针指回了祖先结点。

## 教训

写递归先写基例，再写递归步，并确认每次调用规模严格变小。
遍历可能有环的结构（图、被改坏的树）必须带 `visited`。