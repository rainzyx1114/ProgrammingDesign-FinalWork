---
错误类型：Python
关联知识点：02-字典与集合
创建时间：2026-12-30
---

# KeyError 与字典键不存在

## 现象

```
Traceback (most recent call last):
  File "main.py", line 7, in <module>
    count[w] += 1
KeyError: 'hello'
```

本平台横幅显示 `RuntimeError`、异常类型 `KeyError` 与行号，
此前步骤全部保留。

## 出错代码

```python
count = {}
for w in ["hello", "world", "hello"]:
    count[w] += 1      # 第一次遇到 hello 时键还不存在
```

`d[k]` 在键不存在时抛 `KeyError`，不会自动创建。

## 原因

读不存在的键是错误，不是「返回空」。这和 `list` 越界抛 `IndexError` 同理。
另一个常见来源是键的类型不一致：`d[1]` 和 `d["1"]` 是两个不同的键。

## 修正

```python
# 1.get 带默认值
count[w] = count.get(w, 0) + 1

# 2. defaultdict
from collections import defaultdict
count = defaultdict(int)
count[w] += 1

# 3. Counter（计数就用它）
from collections import Counter
count = Counter(["hello", "world", "hello"])

# 4. 显式判断
if w not in count:
    count[w] = 0
count[w] += 1
```

删除键同理：`del d[k]` 会抛 `KeyError`，用 `d.pop(k, None)` 更安全。

## 怎么在平台里定位

退到抛异常前一步，看「数据结构」面板里字典的键值面板：
目标键确实不在其中。异常那一步的诊断文本里有确切的键名。

## 教训

**读字典之前先确定键一定存在**，否则用 `get` / `defaultdict` / `in`。
计数、分组这类场景直接用 `Counter` / `defaultdict(list)`，别手写初始化。