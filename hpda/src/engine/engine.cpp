#include <hpda/common/common.h>
#include <hpda/engine/engine.h>
#include <queue>
#include <stack>
#include <unordered_map>
#include <unordered_set>

constexpr static uint32_t status_null = 0;
constexpr static uint32_t status_to_p = 1;
constexpr static uint32_t status_p = 2;
constexpr static uint32_t status_end = 3;

namespace hpda {

engine::~engine() {
  for (auto *f : m_functors) {
    if (f != nullptr && f->m_engine == this) {
      f->m_engine = nullptr;
    }
  }
  m_functors.clear();
}

void engine::add_functor(functor *f) {
  if (f == nullptr) {
    return;
  }
  for (const auto *existing : m_functors) {
    if (existing == f) {
      return;
    }
  }
  m_functors.push_back(f);
}
void engine::remove_functor(functor * f){

  bool found = true;
  while(found){
    found = false;
    for(std::vector<functor *>::const_iterator it = m_functors.begin();
    it != m_functors.end(); it++){
      if(*it == f){
        m_functors.erase(it);
        found = true;
        break;
      }
    }
  }
}
void engine::run() {
  build_graph();
  auto outputs = find_outputs();
  if (outputs.empty()) {
    throw std::runtime_error("cannot find output");
  }
  std::queue<functor *> to_process;
  std::stack<functor *> processing;

  for (auto output : outputs) {
    output->m_status = status_to_p;
    to_process.push(output);
  }

  while (!to_process.empty()) {
    // 1. BFS
    do {
      auto f = to_process.front();
      to_process.pop();
      if (f->predecessors().empty()) {
        // it's an extractor
        if (f->process()) {
          f->done_value();
          f->m_status = status_null;
        } else {
          f->m_status = status_end; // extractor.process return false <=> end status
        }
      } else {
        f->m_status = status_p;
        processing.push(f);
      }
      for (auto input : f->predecessors()) {
        if (!input->has_value() && \
            input->m_status != status_to_p && \
            input->m_status != status_p && \
            input->m_status != status_end) {
          to_process.push(input);
          input->m_status = status_to_p;
        }
      }
    } while (!to_process.empty());
    // 2. pop stack
    while (!processing.empty()) {
      auto f = processing.top();

      if (f->process()) {
        f->done_value();
        processing.pop();
        f->m_status = status_null;
      } else {
        f->reset_done_value();
        bool end = true;
        for (auto input : f->predecessors()) {
          if (!input->has_value() && \
              input->m_status != status_end && \
              input->m_status != status_p && \
              input->m_status != status_to_p) {
            to_process.push(input);
            input->m_status = status_to_p;
            end = false;
          }
        }
        if (!end) {
          break;
        }
        processing.pop();
        f->m_status = status_end;
      }
    }
    // 3. prepare BFS
    if (to_process.empty()) {
      for (auto output : outputs) {
        if (output->m_status != status_end &&
            output->m_status != status_to_p &&
            output->m_status != status_p) {
          to_process.push(output);
          output->m_status = status_to_p;
        }
      }
    }
  }
}

void engine::build_graph() {
  m_predecessors.clear();
  m_successors.clear();
  for (auto f : m_functors) {
    if (f == nullptr) {
      continue;
    }
    if (m_predecessors.find(f) == m_predecessors.end()) {
      m_predecessors.insert(std::make_pair(f, std::unordered_set<functor *>()));
    }
    if (m_successors.find(f) == m_successors.end()) {
      m_successors.insert(std::make_pair(f, std::unordered_set<functor *>()));
    }
    for (auto input : f->predecessors()) {
      if (input == nullptr) {
        continue;
      }
      if (m_successors.find(input) == m_successors.end()) {
        m_successors.insert(
            std::make_pair(input, std::unordered_set<functor *>()));
      }
      if (m_predecessors.find(input) == m_predecessors.end()) {
        m_predecessors.insert(
            std::make_pair(input, std::unordered_set<functor *>()));
      }
      m_successors[input].insert(f);
      m_predecessors[f].insert(input);
    }
    f->m_status = status_null;
  }

  // Detect cycles via 3-color iterative DFS (0=unvisited, 1=visiting, 2=done).
  std::unordered_map<functor *, uint8_t> color;
  for (const auto &kv : m_successors) {
    functor *start = kv.first;
    if (color[start] != 0) {
      continue;
    }
    std::vector<std::pair<functor *, bool>> stack;
    stack.push_back(std::make_pair(start, false));
    while (!stack.empty()) {
      auto item = stack.back();
      stack.pop_back();
      functor *node = item.first;
      if (item.second) {
        color[node] = 2;
        continue;
      }
      if (color[node] == 2) {
        continue;
      }
      if (color[node] == 1) {
        throw std::runtime_error("cycle detected in hpda engine graph");
      }
      color[node] = 1;
      stack.push_back(std::make_pair(node, true));
      auto succ_it = m_successors.find(node);
      if (succ_it != m_successors.end()) {
        for (functor *next : succ_it->second) {
          if (color[next] == 1) {
            throw std::runtime_error("cycle detected in hpda engine graph");
          }
          if (color[next] == 0) {
            stack.push_back(std::make_pair(next, false));
          }
        }
      }
    }
  }
}

std::vector<functor *> engine::find_outputs() const {
  std::vector<functor *> ret;
  for (const auto &it : m_successors) {
    if (it.second.empty()) {
      ret.push_back(it.first);
    }
  }
  return ret;
}

bool engine::contain_same_successor(functor *f1, functor *f2,
                                    functor *succ) const {
  auto it1 = m_successors.find(f1);
  auto it2 = m_successors.find(f2);
  if (it1 == m_successors.end() || it2 == m_successors.end()) {
    return false;
  }
  return it1->second.find(succ) != it1->second.end() &&
         it2->second.find(succ) != it2->second.end();
}

bool engine::is_output(functor *f) const {
  auto it = m_successors.find(f);
  if (it == m_successors.end()) {
    return false;
  }
  return it->second.empty();
}
} // namespace hpda
