---
错误类型：Python
关联知识点：01-列表与元组
创建时间：2026-12-30
---

# IndexError 列表下标越界

## 现象

```
IndexError: list index out of range
```

## 出错代码

```python
a = [1, 2, 3]
for i in range(len(a) + 1):    # 多跑一次
    print(a[i])
```

```python
# 边遍历边删，下标错位
for i in range(len(a)):
    if a[i] == 2:
        a.pop(i)               # 删完之后 len 变了，后面的 i 越界
```

```python
# 空列表取首元素
first = a[0]                   # a 为空时抛异常
```

## 原因

长度 n 的列表合法下标是 `0 .. n-1`（负数下标 `-n .. -1`）。
`range(len(a)+1)` 多一个；遍历中删除会让长度收缩而下标继续增长。

注意 Python 的负下标是**合法**的：`a[-1]` 是最后一个元素。
所以从 C++ 迁移过来的「越界读」在 Python 里可能不报错而是读到尾部元素——
逻辑错了但没有任何异常，更难查。

## 修正

```python
for x in a:            # 直接迭代元素，不需要下标
    print(x)

for i, x in enumerate(a):   # 需要下标时用 enumerate
    ...

a = [x for x in a if x != 2]   # 删除用重建，不要原地 pop

first = a[0] if a else None    # 空列表先判
```

## 怎么在平台里定位

「数据结构」面板的单元格带下标，越界那一步访问的下标超出格子数。
退到前一步看列表长度，和循环变量对照即可确认。

## 教训

优先迭代元素而不是下标；需要下标用 `enumerate`。
**不要在正向遍历中删除元素**，用列表推导式重建或反向遍历。
空容器永远单独考虑。