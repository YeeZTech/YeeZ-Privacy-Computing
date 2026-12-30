#include <boost/algorithm/string.hpp>
#include <gtest/gtest.h>
#include <hpda/extractor/paged_https_extractor.h>
#include <hpda/extractor/raw_data.h>
#include <hpda/output/memory_output.h>
#include <hpda/processor/transform/json_to_data_batch.h>
#include <iostream>

define_nt(sepal_len, double);
define_nt(sepal_wid, double);
define_nt(petal_len, double);
define_nt(petal_wid, double);
define_nt(species, std::string);

typedef hpda::ntobject<sepal_len, sepal_wid, petal_len, petal_wid, species>
    iris_item_t;

iris_item_t convert_to_iris(const std::string &str) {
  std::vector<std::string> result;
  boost::split(result, str, boost::is_any_of(","));
  if (result.size() != 5) {
    throw std::runtime_error("invalid data");
  }
  iris_item_t ret;
  ret.set<sepal_len, sepal_wid>(std::stod(result[0]), std::stod(result[1]));
  ret.set<petal_len, petal_wid>(std::stod(result[2]), std::stod(result[3]));
  ret.set<species>(result[4]);
  return ret;
}

std::ostream &operator<<(std::ostream &os, const iris_item_t &obj) {
  os << "(" << obj.get<sepal_len>() << ", " << obj.get<sepal_wid>() << ", "
     << obj.get<petal_len>() << ", " << obj.get<petal_wid>() << ", "
     << obj.get<species>() << ")";
  return os;
}

TEST(json_to_data_batch, DISABLED_basic) {
  hpda::extractor::paged_https_extractor phe(
      "https://asresearch.io", "/iris-data?", 85,
      [](const std::string &prefix, int next_index, int page_limit) {
        std::stringstream ss;
        ss << prefix << "index=" << next_index << "&limit=" << page_limit;
        return ss.str();
      },
      [](const boost::property_tree::ptree &tree) {
        return tree.get<int>("start");
      },
      [](const boost::property_tree::ptree &tree) {
        return tree.get<int>("end");
      });

  hpda::engine engine;
  phe.set_engine(&engine);

  hpda::processor::json_to_data_batch<sepal_len, sepal_wid, petal_len,
                                      petal_wid, species>
  trans(
      &phe,
      [](const boost::property_tree::ptree &ptree)
          -> const boost::property_tree::ptree & {
        return ptree.get_child("data");
      },
      convert_to_iris);

  std::cout << "start data" << std::endl;
  while (trans.process()) {
    std::cout << trans.output_value() << std::endl;
  }
  std::cout << "end data" << std::endl;
}

TEST(json_to_data_batch, offline_multi_page_and_empty_array) {
  hpda::extractor::internal::raw_data_impl<std::string> rd;
  hpda::engine engine;
  rd.set_engine(&engine);
  rd.add_data(R"({"data": ["5.1,3.5,1.4,0.2,Iris-setosa", "4.9,3.0,1.4,0.2,Iris-setosa"]})");
  rd.add_data(R"({"data": []})");
  rd.add_data(R"({"data": ["6.0,2.2,4.0,1.0,Iris-versicolor"]})");

  hpda::processor::json_to_data_batch<sepal_len, sepal_wid, petal_len,
                                      petal_wid, species>
      trans(
          &rd,
          [](const boost::property_tree::ptree &ptree)
              -> const boost::property_tree::ptree & {
            return ptree.get_child("data");
          },
          convert_to_iris);
  hpda::output::memory_output<sepal_len, sepal_wid, petal_len, petal_wid,
                              species>
      mo(&trans);
  engine.run();
  ASSERT_EQ(mo.values().size(), 3u);
  EXPECT_EQ(mo.values()[0].get<species>(), "Iris-setosa");
  EXPECT_EQ(mo.values()[2].get<species>(), "Iris-versicolor");
}
