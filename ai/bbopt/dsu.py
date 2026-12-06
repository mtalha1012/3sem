# Union find over any hashable items, with path compression and union by size
class DSU:
    def __init__(self) -> None:
        self.parent: dict = {}
        self.size: dict = {}

    # Find the leader of the set that holds x
    def find(self, x):
        if x not in self.parent:
            self.parent[x] = x
            self.size[x] = 1
            return x
        root = x
        while self.parent[root] != root:
            root = self.parent[root]
        # Point every item on the way straight at the leader
        while self.parent[x] != root:
            self.parent[x], x = root, self.parent[x]
        return root

    # Join the sets that hold a and b, true if they were apart
    def union(self, a, b) -> bool:
        ra = self.find(a)
        rb = self.find(b)
        if ra == rb:
            return False
        # Hang the smaller set under the bigger one
        if self.size[ra] < self.size[rb]:
            ra, rb = rb, ra
        self.parent[rb] = ra
        self.size[ra] += self.size[rb]
        return True
