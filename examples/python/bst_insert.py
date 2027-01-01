class Node:
    def __init__(self, value):
        self.value = value
        self.left = None
        self.right = None


def insert(root, v):
    if root is None:
        return Node(v)
    if v < root.value:
        root.left = insert(root.left, v)
    else:
        root.right = insert(root.right, v)
    return root


def inorder(root, out):
    if root is None:
        return
    inorder(root.left, out)
    out.append(root.value)
    inorder(root.right, out)


root = None
for v in [5, 3, 8, 1, 4, 7, 9]:
    root = insert(root, v)

order = []
inorder(root, order)
print("inorder =", order)