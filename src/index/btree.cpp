#include "btree.h"

#include <cassert>
#include <cstring>

BPlustree::BPlustree(BufferPoolManager* bpm, int max_leaf_size,
                     int max_internal_size)
    : bpm_(bpm),
      root_page_id_(INVALID_PAGE_ID),
      max_leaf_size_(max_leaf_size),
      max_internal_size_(max_internal_size) {}

page_id_t BPlustree::FindLeaf(int32_t key) {
  page_id_t cur = root_page_id_;
  while (true) {
    Page* p = bpm_->FetchPage(cur);
    assert(p != nullptr);

    BTreePageHeader* hdr = reinterpret_cast<BTreePageHeader*>(p->GetData());
    if (hdr->node_type == BTreeNodeType::LEAF) {
      bpm_->UnpinPage(cur, false);
      return cur;
    }
    BtreeInternalPage node(p->GetData(), false, max_internal_size_);
    int child_idx = node.LookupChildIndex(key);
    page_id_t next = node.ChildAt(child_idx);
    bpm_->UnpinPage(cur, false);
    cur = next;
  }
}

bool BPlustree::GetValue(int32_t key, RID* result) {
  if (IsEmpty()) return false;
  page_id_t leaf_pid = FindLeaf(key);
  Page* p = bpm_->FetchPage(leaf_pid);
  assert(p != nullptr);

  BTreeLeafPage leaf(p->GetData(), false, max_leaf_size_);
  bool found = false;
  for (int i = 0; i < leaf.GetSize(); i++) {
    if (leaf.KeyAt(i) == key) {
      *result = leaf.ValueAt(i);
      found = true;
      break;
    }
  }
  bpm_->UnpinPage(leaf_pid, false);
  return found;
}

bool BPlustree::Insert(int32_t key, const RID& value) {
  // Start with a single leaf when the tree has no root yet.
  if (IsEmpty()) {
    page_id_t pid;
    Page* p = bpm_->NewPage(&pid);
    assert(p != nullptr);
    BTreeLeafPage leaf(p->GetData(), true, max_leaf_size_);
    leaf.SetKeyAt(0, key);
    leaf.SetValueAt(0, value);

    reinterpret_cast<BTreePageHeader*>(p->GetData())->size = 1;
    bpm_->UnpinPage(pid, true);
    root_page_id_ = pid;
    return true;
  }
  // Find the leaf where this key belongs.
  page_id_t leaf_pid = FindLeaf(key);
  Page* p = bpm_->FetchPage(leaf_pid);
  assert(p != nullptr);
  BTreeLeafPage leaf(p->GetData(), false, max_leaf_size_);
  BTreePageHeader* hdr = reinterpret_cast<BTreePageHeader*>(p->GetData());
  // This tree stores one value per key.
  for (int i = 0; i < leaf.GetSize(); i++) {
    if (key == leaf.KeyAt(i)) {
      bpm_->UnpinPage(leaf_pid, false);
      return false;
    }
  }
  int pos = leaf.GetSize();
  for (int i = 0; i < leaf.GetSize(); i++) {
    if (key < leaf.KeyAt(i)) {
      pos = i;
      break;
    }
  }

  char* raw = p->GetData();
  char* pairs_start = raw + sizeof(BTreePageHeader);
  int pair_size = sizeof(int32_t) + sizeof(RID);
  if (pos < leaf.GetSize()) {
    memmove(pairs_start + (pos + 1) * pair_size, pairs_start + (pos)*pair_size,
            pair_size * (leaf.GetSize() - pos));
  }
  leaf.SetKeyAt(pos, key);
  leaf.SetValueAt(pos, value);
  hdr->size++;
  int new_size = hdr->size;
  bpm_->UnpinPage(leaf_pid, true);

  if (new_size > max_leaf_size_) {
    SplitLeaf(leaf_pid);
  }
  return true;
}

// Split a full leaf and move its upper half into a new leaf.
void BPlustree::SplitLeaf(page_id_t leaf_pid) {
  Page* old_p = bpm_->FetchPage(leaf_pid);
  assert(old_p != nullptr);
  BTreeLeafPage old_leaf(old_p->GetData(), false, max_leaf_size_);
  BTreePageHeader* old_hdr =
      reinterpret_cast<BTreePageHeader*>(old_p->GetData());

  int total = old_leaf.GetSize();
  int left_n = total / 2;
  int right_n = total - left_n;
  page_id_t new_pid;
  Page* new_p = bpm_->NewPage(&new_pid);
  assert(new_p != nullptr);
  BTreeLeafPage new_leaf(new_p->GetData(), true, max_leaf_size_);
  BTreePageHeader* new_hdr =
      reinterpret_cast<BTreePageHeader*>(new_p->GetData());
  int pair_size = sizeof(int32_t) + sizeof(RID);
  char* old_pairs = old_p->GetData() + sizeof(BTreePageHeader);
  char* new_pairs = new_p->GetData() + sizeof(BTreePageHeader);
  memcpy(new_pairs, old_pairs + pair_size * left_n, right_n * pair_size);
  new_hdr->size = right_n;
  old_hdr->size = left_n;
  new_hdr->next_leaf_id = old_hdr->next_leaf_id;
  old_hdr->next_leaf_id = new_pid;
  int32_t push_key = new_leaf.KeyAt(0);
  new_hdr->parent_id = old_hdr->parent_id;
  bpm_->UnpinPage(leaf_pid, true);
  bpm_->UnpinPage(new_pid, true);
  PushUpToParent(leaf_pid, push_key, new_pid);
}

// Add the new right child to the parent.
void BPlustree::PushUpToParent(page_id_t child_pid, int32_t new_key,
                               page_id_t new_child_pid) {
  Page* child_p = bpm_->FetchPage(child_pid);
  assert(child_p != nullptr);
  BTreePageHeader* child_hdr =
      reinterpret_cast<BTreePageHeader*>(child_p->GetData());
  page_id_t parent_pid = child_hdr->parent_id;
  bpm_->UnpinPage(child_pid, false);
  // The split reached the root, so create a new root.
  if (parent_pid == INVALID_PAGE_ID) {
    page_id_t new_root_pid;
    Page* root_p = bpm_->NewPage(&new_root_pid);
    assert(root_p != nullptr);
    BtreeInternalPage new_root(root_p->GetData(), true, max_internal_size_);
    BTreePageHeader* root_hdr =
        reinterpret_cast<BTreePageHeader*>(root_p->GetData());
    new_root.SetChildAt(0, child_pid);
    new_root.SetKeyAt(1, new_key);
    new_root.SetChildAt(1, new_child_pid);
    root_hdr->size = 1;
    auto set_parent = [&](page_id_t pid) {
      Page* pp = bpm_->FetchPage(pid);
      reinterpret_cast<BTreePageHeader*>(pp->GetData())->parent_id =
          new_root_pid;
      bpm_->UnpinPage(pid, true);
    };
    set_parent(child_pid);
    set_parent(new_child_pid);
    bpm_->UnpinPage(new_root_pid, true);
    root_page_id_ = new_root_pid;
    return;
  }
  // Insert the separator key and new child into the existing parent.
  Page* par_p = bpm_->FetchPage(parent_pid);
  assert(par_p != nullptr);
  BtreeInternalPage parent(par_p->GetData(), false, max_internal_size_);
  BTreePageHeader* par_hdr =
      reinterpret_cast<BTreePageHeader*>(par_p->GetData());
  int n = parent.GetSize();
  int pos = n + 1;
  for (int i = 1; i <= n; i++) {
    if (new_key < parent.KeyAt(i)) {
      pos = i;
      break;
    }
  }
  for (int i = n; i >= pos; i--) {
    parent.SetKeyAt(i + 1, parent.KeyAt(i));
    parent.SetChildAt(i + 1, parent.ChildAt(i));
  }
  parent.SetKeyAt(pos, new_key);
  parent.SetChildAt(pos, new_child_pid);
  par_hdr->size++;
  int new_par_size = par_hdr->size;
  Page* nc_p = bpm_->FetchPage(new_child_pid);
  reinterpret_cast<BTreePageHeader*>(nc_p->GetData())->parent_id = parent_pid;
  bpm_->UnpinPage(new_child_pid, true);
  bpm_->UnpinPage(parent_pid, true);
  if (new_par_size > max_internal_size_) {
    SplitInternal(parent_pid);
  }
}
void BPlustree::SplitInternal(page_id_t pid) {
  Page* old_p = bpm_->FetchPage(pid);
  assert(old_p != nullptr);
  BtreeInternalPage old_node(old_p->GetData(), false, max_internal_size_);
  BTreePageHeader* old_hdr =
      reinterpret_cast<BTreePageHeader*>(old_p->GetData());
  int n = old_node.GetSize();
  int mid = n / 2;
  int32_t push_key = old_node.KeyAt(mid);
  page_id_t new_pid;
  Page* new_p = bpm_->NewPage(&new_pid);
  assert(new_p != nullptr);
  BtreeInternalPage new_node(new_p->GetData(), true, max_internal_size_);
  BTreePageHeader* new_hdr =
      reinterpret_cast<BTreePageHeader*>(new_p->GetData());
  new_node.SetChildAt(0, old_node.ChildAt(mid));
  int new_size = 0;
  for (int i = mid + 1; i <= n; i++) {
    new_size++;
    new_node.SetChildAt(new_size, old_node.ChildAt(i));
    new_node.SetKeyAt(new_size, old_node.KeyAt(i));
  }
  new_hdr->size = new_size;
  new_hdr->parent_id = old_hdr->parent_id;
  for (int i = 0; i <= new_size; i++) {
    page_id_t c = new_node.ChildAt(i);
    Page* cp = bpm_->FetchPage(c);
    reinterpret_cast<BTreePageHeader*>(cp->GetData())->parent_id = new_pid;
    bpm_->UnpinPage(c, true);
  }
  old_hdr->size = mid - 1;
  bpm_->UnpinPage(new_pid, true);
  bpm_->UnpinPage(pid, true);
  PushUpToParent(pid, push_key, new_pid);
}

void BPlustree::RangeScan(int32_t low, int32_t high,
                          std::function<void(int32_t, const RID&)> cb) {
  if (IsEmpty()) return;
  page_id_t cur = FindLeaf(low);
  while (cur != INVALID_PAGE_ID) {
    Page* p = bpm_->FetchPage(cur);
    assert(p != nullptr);
    BTreeLeafPage leaf(p->GetData(), false, max_leaf_size_);
    BTreePageHeader* hdr = reinterpret_cast<BTreePageHeader*>(p->GetData());
    page_id_t next = hdr->next_leaf_id;
    bool done = false;
    for (int i = 0; i < leaf.GetSize(); i++) {
      int32_t k = leaf.KeyAt(i);
      if (k > high) {
        done = true;
        break;
      }
      if (k >= low) cb(k, leaf.ValueAt(i));
    }
    bpm_->UnpinPage(cur, false);
    if (done) break;
    cur = next;
  }
}
bool BPlustree::Delete(int32_t key) {
  if (IsEmpty()) return false;
  page_id_t leaf_pid = FindLeaf(key);
  Page* p = bpm_->FetchPage(leaf_pid);
  assert(p != nullptr);
  BTreeLeafPage leaf(p->GetData(), false, max_leaf_size_);
  BTreePageHeader* hdr = reinterpret_cast<BTreePageHeader*>(p->GetData());
  int pos = -1;
  for (int i = 0; i < leaf.GetSize(); i++) {
    if (leaf.KeyAt(i) == key) {
      pos = i;
      break;
    }
  }
  if (pos == -1) {
    bpm_->UnpinPage(leaf_pid, false);
    return false;
  }
  int pairs_size = sizeof(int32_t) + sizeof(RID);
  char* pairs = p->GetData() + sizeof(BTreePageHeader);
  int n = leaf.GetSize();
  if (pos < n - 1) {
    memmove(pairs + pos * pairs_size, pairs + (pos + 1) * pairs_size,
            (n - pos - 1) * pairs_size);
  }
  hdr->size--;
  int new_size = hdr->size;
  bool is_root = (leaf_pid == root_page_id_);
  bpm_->UnpinPage(leaf_pid, true);
  int min_size = (max_leaf_size_ + 1) / 2;
  if (is_root && new_size == 0) {
    root_page_id_ = INVALID_PAGE_ID;
    bpm_->DeletePage(leaf_pid);
  } else if (new_size < min_size && !is_root) {
    FixLeafUnderflow(leaf_pid);
  }
  return true;
}
void BPlustree::FixLeafUnderflow(page_id_t leaf_pid) {
  // Find the parent so we can locate this leaf among its children.
  Page* lp = bpm_->FetchPage(leaf_pid);
  BTreePageHeader* l_hdr = reinterpret_cast<BTreePageHeader*>(lp->GetData());
  page_id_t parent_pid = l_hdr->parent_id;
  bpm_->UnpinPage(leaf_pid, false);
  if (parent_pid == INVALID_PAGE_ID) return;
  Page* par_p = bpm_->FetchPage(parent_pid);
  BtreeInternalPage parent(par_p->GetData(), false, max_internal_size_);
  BTreePageHeader* par_hdr =
      reinterpret_cast<BTreePageHeader*>(par_p->GetData());
  // Find this leaf's position in the parent.
  int idx = -1;

  for (int i = 0; i <= par_hdr->size; i++) {
    if (parent.ChildAt(i) == leaf_pid) {
      idx = i;
      break;
    }
  }
  assert(idx != -1);
  int pairs_size = sizeof(int32_t) + sizeof(RID);
  // Borrow the largest entry from the left sibling when it has spare entries.
  if (idx > 0) {
    page_id_t left_pid = parent.ChildAt(idx - 1);
    Page* left_p = bpm_->FetchPage(left_pid);
    BTreeLeafPage left_leaf(left_p->GetData(), false, max_leaf_size_);
    BTreePageHeader* left_hdr =
        reinterpret_cast<BTreePageHeader*>(left_p->GetData());
    int min_size = (max_leaf_size_ + 1) / 2;
    if (left_hdr->size > min_size) {
      Page* cur_p = bpm_->FetchPage(leaf_pid);
      BTreeLeafPage cur_leaf(cur_p->GetData(), false, max_leaf_size_);
      BTreePageHeader* cur_hdr =
          reinterpret_cast<BTreePageHeader*>(cur_p->GetData());

      char* cur_pairs = cur_p->GetData() + sizeof(BTreePageHeader);
      memmove(cur_pairs + pairs_size, cur_pairs, (cur_hdr->size) * pairs_size);
      int last = left_hdr->size - 1;
      cur_leaf.SetKeyAt(0, left_leaf.KeyAt(last));
      cur_leaf.SetValueAt(0, left_leaf.ValueAt(last));
      cur_hdr->size++;
      left_hdr->size--;
      parent.SetKeyAt(idx, cur_leaf.KeyAt(0));  // update parent key

      bpm_->UnpinPage(leaf_pid, true);
      bpm_->UnpinPage(left_pid, true);
      bpm_->UnpinPage(parent_pid, true);
      return;
    }
    bpm_->UnpinPage(left_pid, false);
  }
  if (idx < par_hdr->size) {
    page_id_t right_pid = parent.ChildAt(idx + 1);
    Page* right_p = bpm_->FetchPage(right_pid);
    BTreeLeafPage right_leaf(right_p->GetData(), false, max_leaf_size_);
    BTreePageHeader* right_hdr =
        reinterpret_cast<BTreePageHeader*>(right_p->GetData());
    int min_size = (max_leaf_size_ + 1) / 2;
    if (right_hdr->size > min_size) {
      Page* cur_p = bpm_->FetchPage(leaf_pid);
      BTreeLeafPage cur_leaf(cur_p->GetData(), false, max_leaf_size_);
      BTreePageHeader* cur_hdr =
          reinterpret_cast<BTreePageHeader*>(cur_p->GetData());
      cur_leaf.SetKeyAt(cur_hdr->size, right_leaf.KeyAt(0));
      cur_leaf.SetValueAt(cur_hdr->size, right_leaf.ValueAt(0));
      cur_hdr->size++;
      char* right_pairs = right_p->GetData() + sizeof(BTreePageHeader);
      memmove(right_pairs, right_pairs + pairs_size,
              (right_hdr->size - 1) * pairs_size);
      right_hdr->size--;

      parent.SetKeyAt(idx + 1, right_leaf.KeyAt(0));
      bpm_->UnpinPage(leaf_pid, true);
      bpm_->UnpinPage(right_pid, true);
      bpm_->UnpinPage(parent_pid, true);
      return;
    }
    bpm_->UnpinPage(right_pid, false);
  }
  // Neither sibling can lend an entry, so merge with one of them.
  if (idx > 0) {
    page_id_t left_pid = parent.ChildAt(idx - 1);
    Page* left_p = bpm_->FetchPage(left_pid);
    Page* cur_p = bpm_->FetchPage(leaf_pid);
    BTreeLeafPage left_leaf(left_p->GetData(), false, max_leaf_size_);
    BTreeLeafPage cur_leaf(cur_p->GetData(), false, max_leaf_size_);
    BTreePageHeader* left_hdr =
        reinterpret_cast<BTreePageHeader*>(left_p->GetData());
    BTreePageHeader* cur_hdr =
        reinterpret_cast<BTreePageHeader*>(cur_p->GetData());
    // Append this leaf's entries to the left sibling.
    char* left_pairs = left_p->GetData() + sizeof(BTreePageHeader);
    char* cur_pairs = cur_p->GetData() + sizeof(BTreePageHeader);
    memcpy(left_pairs + (left_hdr->size) * pairs_size, cur_pairs,
           pairs_size * (cur_hdr->size));
    left_hdr->size += cur_hdr->size;
    left_hdr->next_leaf_id = cur_hdr->next_leaf_id;
    bpm_->UnpinPage(left_pid, true);
    bpm_->UnpinPage(leaf_pid, false);
    bpm_->DeletePage(leaf_pid);
    for (int i = idx; i < par_hdr->size; i++) {
      parent.SetKeyAt(i, parent.KeyAt(i + 1));
      parent.SetChildAt(i, parent.ChildAt(i + 1));
    }
    par_hdr->size--;
    int new_par_size = par_hdr->size;
    bool was_root = (parent_pid == root_page_id_);
    bpm_->UnpinPage(parent_pid, true);
    // Removing this child may leave the parent underfull.
    int min_int = (max_internal_size_ + 1) / 2;
    if (was_root && new_par_size == 0) {
      root_page_id_ = left_pid;
      Page* lp2 = bpm_->FetchPage(left_pid);
      reinterpret_cast<BTreePageHeader*>(lp2->GetData())->parent_id =
          INVALID_PAGE_ID;
      bpm_->UnpinPage(left_pid, true);
      bpm_->DeletePage(parent_pid);
    } else if (new_par_size < min_int && !was_root) {
      FixInternalUnderflow(parent_pid);
    }
  } else {
    page_id_t right_pid = parent.ChildAt(idx + 1);
    Page* cur_p = bpm_->FetchPage(leaf_pid);
    Page* right_p = bpm_->FetchPage(right_pid);
    BTreeLeafPage cur_leaf(cur_p->GetData(), false, max_leaf_size_);
    BTreeLeafPage right_leaf(right_p->GetData(), false, max_leaf_size_);
    BTreePageHeader* right_hdr =
        reinterpret_cast<BTreePageHeader*>(right_p->GetData());
    BTreePageHeader* cur_hdr =
        reinterpret_cast<BTreePageHeader*>(cur_p->GetData());

    char* cur_pairs = cur_p->GetData() + sizeof(BTreePageHeader);
    char* right_pairs = right_p->GetData() + sizeof(BTreePageHeader);
    memcpy(cur_pairs + pairs_size * cur_hdr->size, right_pairs,
           pairs_size * right_hdr->size);
    cur_hdr->size += right_hdr->size;
    cur_hdr->next_leaf_id = right_hdr->next_leaf_id;

    bpm_->UnpinPage(leaf_pid, true);
    bpm_->UnpinPage(right_pid, false);
    bpm_->DeletePage(right_pid);

    for (int i = idx + 1; i < par_hdr->size; i++) {
      parent.SetKeyAt(i, parent.KeyAt(i + 1));
      parent.SetChildAt(i, parent.ChildAt(i + 1));
    }
    par_hdr->size--;
    int new_par_size = par_hdr->size;
    bool was_root = (parent_pid == root_page_id_);
    bpm_->UnpinPage(parent_pid, true);
    int min_int = (max_internal_size_ + 1) / 2;
    if (was_root && new_par_size == 0) {
      root_page_id_ = leaf_pid;
      Page* cp = bpm_->FetchPage(leaf_pid);
      reinterpret_cast<BTreePageHeader*>(cp->GetData())->parent_id =
          INVALID_PAGE_ID;
      bpm_->UnpinPage(leaf_pid, true);
      bpm_->DeletePage(parent_pid);
    } else if (new_par_size < min_int && !was_root) {
      FixInternalUnderflow(parent_pid);
    }
  }
}

// Restore the minimum number of children in an internal node.
void BPlustree::FixInternalUnderflow(page_id_t pid) {
  Page* np = bpm_->FetchPage(pid);
  BTreePageHeader* n_hdr = reinterpret_cast<BTreePageHeader*>(np->GetData());
  page_id_t parent_pid = n_hdr->parent_id;
  bpm_->UnpinPage(pid, false);

  if (parent_pid == INVALID_PAGE_ID) return;
  Page* par_p = bpm_->FetchPage(parent_pid);
  BtreeInternalPage parent(par_p->GetData(), false, max_internal_size_);
  BTreePageHeader* par_hdr =
      reinterpret_cast<BTreePageHeader*>(par_p->GetData());

  int idx = -1;

  for (int i = 0; i <= par_hdr->size; i++) {
    if (parent.ChildAt(i) == pid) {
      idx = i;
      break;
    }
  }
  assert(idx != -1);
  int min_int = (max_internal_size_ + 1) / 2;
  // Move the left sibling's last child into this node.
  if (idx > 0) {
    page_id_t left_pid = parent.ChildAt(idx - 1);
    Page* left_p = bpm_->FetchPage(left_pid);
    BtreeInternalPage left_node(left_p->GetData(), false, max_internal_size_);
    BTreePageHeader* left_hdr =
        reinterpret_cast<BTreePageHeader*>(left_p->GetData());
    if (left_hdr->size > min_int) {
      Page* cur_p = bpm_->FetchPage(pid);
      BtreeInternalPage cur_node(cur_p->GetData(), false, max_internal_size_);
      BTreePageHeader* cur_hdr =
          reinterpret_cast<BTreePageHeader*>(cur_p->GetData());
      for (int i = cur_hdr->size; i >= 1; i--) {
        cur_node.SetChildAt(i + 1, cur_node.ChildAt(i));
        cur_node.SetKeyAt(i + 1, cur_node.KeyAt(i));
      }
      cur_node.SetChildAt(1, cur_node.ChildAt(0));
      cur_node.SetKeyAt(1, parent.KeyAt(idx));
      cur_node.SetChildAt(0, left_node.ChildAt(left_hdr->size));
      cur_hdr->size++;
      parent.SetKeyAt(idx, left_node.KeyAt(left_hdr->size));
      left_hdr->size--;
      page_id_t moved = cur_node.ChildAt(0);
      Page* moved_p = bpm_->FetchPage(moved);
      reinterpret_cast<BTreePageHeader*>(moved_p->GetData())->parent_id = pid;
      bpm_->UnpinPage(moved, true);

      bpm_->UnpinPage(pid, true);
      bpm_->UnpinPage(left_pid, true);
      bpm_->UnpinPage(parent_pid, true);
      return;
    }
    bpm_->UnpinPage(left_pid, false);
  }
  // Move the right sibling's first child into this node.
  if (idx < par_hdr->size) {
    page_id_t right_pid = parent.ChildAt(idx + 1);
    Page* right_p = bpm_->FetchPage(right_pid);
    BtreeInternalPage right_node(right_p->GetData(), false, max_internal_size_);
    BTreePageHeader* right_hdr =
        reinterpret_cast<BTreePageHeader*>(right_p->GetData());
    if (right_hdr->size > min_int) {
      Page* cur_p = bpm_->FetchPage(pid);
      BtreeInternalPage cur_node(cur_p->GetData(), false, max_internal_size_);
      BTreePageHeader* cur_hdr =
          reinterpret_cast<BTreePageHeader*>(cur_p->GetData());
      cur_hdr->size++;
      cur_node.SetKeyAt(cur_hdr->size, parent.KeyAt(idx + 1));
      cur_node.SetChildAt(cur_hdr->size, right_node.ChildAt(0));
      parent.SetKeyAt(idx + 1, right_node.KeyAt(1));
      right_node.SetChildAt(0, right_node.ChildAt(1));
      for (int i = 1; i < right_hdr->size; i++) {
        right_node.SetKeyAt(i, right_node.KeyAt(i + 1));
        right_node.SetChildAt(i, right_node.ChildAt(i + 1));
      }
      right_hdr->size--;
      page_id_t moved = cur_node.ChildAt(cur_hdr->size);
      Page* moved_p = bpm_->FetchPage(moved);
      reinterpret_cast<BTreePageHeader*>(moved_p->GetData())->parent_id = pid;
      bpm_->UnpinPage(moved, true);
      bpm_->UnpinPage(pid, true);
      bpm_->UnpinPage(right_pid, true);
      bpm_->UnpinPage(parent_pid, true);
      return;
    }
    bpm_->UnpinPage(right_pid, false);
  }
  // No sibling can lend a child, so merge the nodes.
  // Prefer merging with the left sibling when one exists (matches
  // FixLeafUnderflow's convention), otherwise merge the right sibling into this
  // node. This branch must be reachable regardless of idx, including when idx
  // is the last child of the parent.
  if (idx > 0) {
    page_id_t left_pid = parent.ChildAt(idx - 1);
    Page* left_p = bpm_->FetchPage(left_pid);
    Page* cur_p = bpm_->FetchPage(pid);
    BtreeInternalPage left_node(left_p->GetData(), false, max_internal_size_);
    BtreeInternalPage cur_node(cur_p->GetData(), false, max_internal_size_);
    BTreePageHeader* left_hdr =
        reinterpret_cast<BTreePageHeader*>(left_p->GetData());
    BTreePageHeader* cur_hdr =
        reinterpret_cast<BTreePageHeader*>(cur_p->GetData());

    int cur_size = cur_hdr->size;
    int sep = left_hdr->size + 1;
    left_node.SetKeyAt(sep, parent.KeyAt(idx));
    left_node.SetChildAt(sep, cur_node.ChildAt(0));
    left_hdr->size++;
    for (int i = 1; i <= cur_size; i++) {
      left_node.SetKeyAt(left_hdr->size + 1, cur_node.KeyAt(i));
      left_node.SetChildAt(left_hdr->size + 1, cur_node.ChildAt(i));
      left_hdr->size++;
    }
    // Re-parent only the children that moved from cur into left (indices
    // sep..left_hdr->size); left's own pre-existing children are untouched.
    for (int i = sep; i <= left_hdr->size; i++) {
      Page* cp = bpm_->FetchPage(left_node.ChildAt(i));
      reinterpret_cast<BTreePageHeader*>(cp->GetData())->parent_id = left_pid;
      bpm_->UnpinPage(left_node.ChildAt(i), true);
    }
    bpm_->UnpinPage(left_pid, true);
    bpm_->UnpinPage(pid, false);
    bpm_->DeletePage(pid);

    for (int i = idx; i < par_hdr->size; i++) {
      parent.SetKeyAt(i, parent.KeyAt(i + 1));
      parent.SetChildAt(i, parent.ChildAt(i + 1));
    }
    par_hdr->size--;
    int new_par_size = par_hdr->size;
    bool was_root = (parent_pid == root_page_id_);
    bpm_->UnpinPage(parent_pid, true);

    if (was_root && new_par_size == 0) {
      root_page_id_ = left_pid;
      Page* lp2 = bpm_->FetchPage(left_pid);
      reinterpret_cast<BTreePageHeader*>(lp2->GetData())->parent_id =
          INVALID_PAGE_ID;
      bpm_->UnpinPage(left_pid, true);
      bpm_->DeletePage(parent_pid);
    } else if (new_par_size < min_int && !was_root) {
      FixInternalUnderflow(parent_pid);
    }
    return;
  }
  {
    // This is the leftmost child, so merge the right sibling into it.
    page_id_t right_pid = parent.ChildAt(idx + 1);
    Page* cur_p = bpm_->FetchPage(pid);
    Page* right_p = bpm_->FetchPage(right_pid);
    BtreeInternalPage cur_node(cur_p->GetData(), false, max_internal_size_);
    BtreeInternalPage right_node(right_p->GetData(), false, max_internal_size_);
    BTreePageHeader* cur_hdr =
        reinterpret_cast<BTreePageHeader*>(cur_p->GetData());
    BTreePageHeader* right_hdr =
        reinterpret_cast<BTreePageHeader*>(right_p->GetData());
    int right_size = right_hdr->size;
    cur_hdr->size++;
    cur_node.SetKeyAt(cur_hdr->size, parent.KeyAt(idx + 1));
    cur_node.SetChildAt(cur_hdr->size, right_node.ChildAt(0));
    for (int i = 1; i <= right_size; i++) {
      cur_hdr->size++;
      cur_node.SetKeyAt(cur_hdr->size, right_node.KeyAt(i));
      cur_node.SetChildAt(cur_hdr->size, right_node.ChildAt(i));
    }
    // Re-parent only the children that moved from right into cur.
    int merge_start = cur_hdr->size - right_size;
    for (int i = merge_start; i <= cur_hdr->size; i++) {
      Page* cp = bpm_->FetchPage(cur_node.ChildAt(i));
      reinterpret_cast<BTreePageHeader*>(cp->GetData())->parent_id = pid;
      bpm_->UnpinPage(cur_node.ChildAt(i), true);
    }
    bpm_->UnpinPage(pid, true);
    bpm_->UnpinPage(right_pid, false);
    bpm_->DeletePage(right_pid);

    for (int i = idx + 1; i < par_hdr->size; i++) {
      parent.SetKeyAt(i, parent.KeyAt(i + 1));
      parent.SetChildAt(i, parent.ChildAt(i + 1));
    }
    par_hdr->size--;
    int new_par_size = par_hdr->size;
    bool was_root = (parent_pid == root_page_id_);
    bpm_->UnpinPage(parent_pid, true);

    if (was_root && new_par_size == 0) {
      root_page_id_ = pid;
      Page* cp = bpm_->FetchPage(pid);
      reinterpret_cast<BTreePageHeader*>(cp->GetData())->parent_id =
          INVALID_PAGE_ID;
      bpm_->UnpinPage(pid, true);
      bpm_->DeletePage(parent_pid);
    } else if (new_par_size < min_int && !was_root) {
      FixInternalUnderflow(parent_pid);
    }
  }
}