#include "person_reader.h"
#include "../common.h"
#include <climits>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

void *create_item_reader(const char *file_path, int len) {
  if (file_path == nullptr || len <= 0) {
    return nullptr;
  }
  try {
    std::string path(file_path, static_cast<size_t>(len));
    auto f = std::unique_ptr<file_t>(new file_t());
    f->open_for_read(path.c_str());
    f->reset_read_item();
    return f.release();
  } catch (...) {
    return nullptr;
  }
}

int reset_for_read(void *handle) {
  if (handle == nullptr) {
    return -1;
  }
  try {
    auto *f = static_cast<file_t *>(handle);
    f->reset_read_item();
    return 0;
  } catch (...) {
    return -1;
  }
}

int read_item_data(void *handle, char *buf, int *len) {
  if (handle == nullptr || buf == nullptr || len == nullptr || *len < 0) {
    return -1;
  }
  try {
    auto *f = static_cast<file_t *>(handle);
    size_t s = 0;
    const int ret = f->next_item(buf, static_cast<size_t>(*len), s);
    if (ret == file_t::succ) {
      if (s > static_cast<size_t>(INT_MAX)) {
        return -1;
      }
      *len = static_cast<int>(s);
      return 0;
    }
    if (ret == file_t::eof) {
      *len = 0;
      return 1;
    }
    *len = s > static_cast<size_t>(INT_MAX) ? INT_MAX : static_cast<int>(s);
    return -1;
  } catch (...) {
    return -1;
  }
}

int close_item_reader(void *handle) {
  if (handle == nullptr) {
    return 0;
  }
  try {
    auto *f = static_cast<file_t *>(handle);
    f->close();
    delete f;
    return 0;
  } catch (...) {
    return -1;
  }
}

uint64_t get_item_number(void *handle) {
  if (handle == nullptr) {
    return 0;
  }
  try {
    auto *f = static_cast<file_t *>(handle);
    return f->item_number();
  } catch (...) {
    return 0;
  }
}
