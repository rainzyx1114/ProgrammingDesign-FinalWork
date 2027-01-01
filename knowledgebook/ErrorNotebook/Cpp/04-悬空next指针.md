---
错误类型：Cpp
关联知识点：01-链表, 01-指针与内存
创建时间：2026-12-30
---

# 悬空 next 指针与丢失后继

## 现象

反转/删除链表结点后，遍历只走了一两步就停，或者崩溃，
或者剩下的结点全都访问不到了（内存泄漏）。

## 出错代码

```cpp
Node *prev = nullptr, *cur = head;
while (cur) {
    cur->next = prev;   // 错：还没存后继就把 next 覆盖了
    prev = cur;
    cur = cur->next;    // 此时 cur->next 就是 prev，往回走了
}
```

```cpp
// 删除结点后再读它的 next
Node *p = head;
delete p;
head = p->next;      // 错：p 已经释放
```

## 原因

`cur->next` 是通往剩余链的**唯一**通路。覆盖它之前必须先备份。
同理，`delete` 之后结点内存已归还，任何字段都不可读。

在可视化里这非常直观：覆盖那一步之后，
「数据结构」面板里剩余结点整片消失（不可达），或者箭头开始指向来路。

## 修正

```cpp
// 反转：先存后继
Node *prev = nullptr, *cur = head;
while (cur) {
    Node *nxt = cur->next;   // 1 备份
    cur->next = prev;        // 2 反向
    prev = cur;              // 3 前进
    cur = nxt;
}
head = prev;

// 删除：先取后继再释放
Node *nxt = p->next;
delete p;
head = nxt;
```

## 怎么在平台里定位

逐步执行反转示例，在覆盖 `next` 的那一步停下：
看堆区对象数量有没有骤减，看箭头方向是不是指向了已经走过的结点。
正确版本每一步只有一条箭头掉头，结点总数不变。

## 教训

**改指针之前，先问「我是不是正在切断唯一的通路」。**
释放对象之前，先把还要用的字段拷出来。