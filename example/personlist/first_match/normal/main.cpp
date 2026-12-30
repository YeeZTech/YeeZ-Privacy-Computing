#include "../../common.h"
#include "ypc/common/ignore.h"
#include "ypc/core/block_data_source.h"
#include "ypc/stbox/ebyte.h"
#define EXAMPLE_FM_NORMAL
#include "../enclave/first_match_parser.h"
#undef EXAMPLE_FM_NORMAL
#include <hpda/engine/engine.h>

int main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  std::string fp = "person_list";
  ypc::bytes param =
      ypc::make_bytes<ypc::bytes>::for_package<input_buf_t, input_buf>(
          std::string("421003198607263380"));
  file_t ssf;
  ssf.open_for_read(fp.c_str());
  ypc::block_data_source<file_t> sds(&ssf);
  hpda::engine engine;
  sds.set_engine(&engine);
  first_match_parser fmp(&sds);
  fmp.do_parse(param);
  return 0;
}
