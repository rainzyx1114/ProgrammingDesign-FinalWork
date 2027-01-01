---
错误类型：数据结构
关联知识点：05-图与哈希表, 02-栈与队列
创建时间：2026-12-30
---

# BFS 出队时才标记导致重复入队

## 现象

BFS 结果「看起来对」，但队列长度异常膨胀，稠密图上慢得离谱，
大图直接超时或内存爆掉。层序遍历的层号也可能算错。

## 出错代码

```python
from collections import deque
def bfs(g, s):
    seen = set()
    q = deque([s])
    order = []
    while q:
        u = q.popleft()
        seen.add(u)          # 错：出队时才标记
        order.append(u)
        for v in g[u]:
            if v not in seen:
                q.append(v)
    return order
```

## 原因

`u` 出队之前，它的邻居们已经各自把 `u` 又入队了一次。
一个度为 d 的结点最多被入队 d 次，队列规模从 O(V) 变成 O(E)，
`order` 里还会出现重复结点。

菱形图 `0→1, 0→2, 1→3, 2→3`：结点 3 被入队两次。

## 修正

```python
def bfs(g, s):
    seen = {s}               # 起点入队时就标记
    q = deque([s])
    order = []
    while q:
        u = q.popleft()
        order.append(u)
        for v in g[u]:
            if v not in seen:
                seen.add(v)  # 入队即标记
                q.append(v)
    return order
```

需要层号时，按「当前队列长度」整层处理：

```python
depth = 0
while q:
    for _ in range(len(q)):   # 固定住这一层的结点数
        u = q.popleft()
        ...
    depth += 1
```

## 怎么在平台里定位

看「数据结构」面板里队列的 front/rear 标记与长度：
错误版本同一个顶点编号会在队列里出现多次，正确版本每个编号只出现一次。
本平台还会给当前访问的顶点标 `cur`，能看清访问顺序。

## 教训

**BFS 的 visited 在入队时标记，不是出队时。**
DFS 递归版可以在进入函数时标记，因为「进入」等价于「入队」。
`visited` 用 `set` 不用 `list`，否则判重本身变成 O(n)。