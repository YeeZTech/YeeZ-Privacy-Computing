#!/usr/bin/python3
import os
import re
import sys
import json
import argparse
import pathlib
import subprocess

_IDENT_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]{0,63}$")
_TABLE_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_.]{0,127}$")
_ALLOWED_TYPES = {
    "int", "int8_t", "int16_t", "int32_t", "int64_t",
    "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "float", "double", "bool", "std::string",
}


def validate_identifier(value, label):
    if not isinstance(value, str) or not _IDENT_RE.match(value):
        raise ValueError(f"Invalid {label}: {value!r}")
    return value


def validate_type(value, label):
    if not isinstance(value, str) or value not in _ALLOWED_TYPES:
        raise ValueError(f"Unsupported {label}: {value!r}")
    return value


def validate_table_or_col(value, label):
    if not isinstance(value, str) or not _TABLE_RE.match(value):
        raise ValueError(f"Invalid {label}: {value!r}")
    return value

current_file = os.path.abspath(__file__)
current_dir = os.path.dirname(current_file)
sdk_dir = os.path.dirname(os.path.dirname(current_dir))
csv_dir = os.path.join(current_dir, 'csv')
mysql_dir = os.path.join(current_dir, 'mysql')

def generate_top_cmake(target_dir, name):
    fp = os.path.join(target_dir, "CMakeLists.txt")
    with open(fp, 'w') as cm:
        cm.write("cmake_minimum_required(VERSION 3.15)\n")
        cm.write("project({})\n".format(name))
        cm.write("set(CMAKE_CXX_STANDARD 14)\n")
        cm.write('include_directories("${PROJECT_SOURCE_DIR}")\n')
        cm.write('include_directories("{}")\n'.format(sdk_dir))
        cm.write('include_directories("{}")\n'.format(os.path.join(sdk_dir, "include")))
        cm.write('include_directories("{}")\n'.format(os.path.join(sdk_dir, "vendor/fflib/include")))
        cm.write('link_directories("{}")\n'.format(os.path.join(sdk_dir, "vendor/fflib/lib")))
        cm.write('set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/output/")\n')
        cm.write('set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/output/")\n')
        cm.write('set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/output/")\n')
        cm.write("add_subdirectory(reader)\n")

def generate_reader_cmake(reader_dir, name, config):
    fp = os.path.join(reader_dir, "CMakeLists.txt")
    with open(fp, 'w') as cm:
        if config["type"] == "mysql":
            target = "{}_mysql_reader".format(name)
            cm.write("add_library({} SHARED reader.cpp)\n".format(target))
            cm.write("target_link_libraries({} pthread ff_net ff_sql mysqlcppconn)\n".format(target))
        else:
            target = "{}_csv_reader".format(name)
            cm.write("add_library({} SHARED reader.cpp)\n".format(target))
            cm.write("target_link_libraries({} pthread ff_net)\n".format(target))


def generate_csv_reader_file(cpp, name):
    cpp.write("#include<toolkit/plugins/csv/csv_reader.h>\n")
    cpp.write("typedef ypc::plugins::typed_csv_reader<{}_item_t> {}_reader_t;\n".format(name, name));
    cpp.write("impl_csv_reader({}_reader_t)".format(name))

def generate_mysql_reader_file(cpp, name, config):
    cpp.write("#include<toolkit/plugins/mysql/mysql_reader.h>\n")
    cpp.write("struct _mysql_table_t{")
    cpp.write("constexpr static const char * table_name = \"{}\";".format(config["table_name"]))
    cpp.write("};\n")
    cpp.write("typedef ff::sql::table<ff::sql::mysql<ff::sql::cppconn>, _mysql_table_t");


    schema = config["schema"]
    for item in schema:
        cpp.write(", {}".format(item["name"]))
    cpp.write("> _table_t;")

    cpp.write("typedef ypc::plugins::typed_mysql_reader<{}_item_t, _table_t> {}_reader_t;\n".format(name, name));
    cpp.write("impl_mysql_reader({}_reader_t)".format(name))

def generate_reader_file(target_dir, name, config):
    reader_dir = os.path.join(target_dir, "reader");
    os.mkdir(reader_dir)

    generate_reader_cmake(reader_dir, name, config);
    reader_cpp = os.path.join(reader_dir, "reader.cpp");
    with open(reader_cpp, 'w') as cpp:
        cpp.write('#include "output/user_type.h"\n');
        if config["type"] == "csv":
            generate_csv_reader_file(cpp, name)
        elif config["type"] == "mysql":
            generate_mysql_reader_file(cpp, name, config)
        else:
            print("invalid type {}".format(config["type"]))
            sys.exit(1)

    pass


def build_all(target_dir, config):
    build_dir = os.path.join(target_dir, "build")
    os.mkdir(build_dir)
    subprocess.run(["cmake", "../"], cwd=build_dir, check=True)
    subprocess.run(["make"], cwd=build_dir, check=True)

def check_target_dir(target_dir):
    td = "";
    if os.path.isabs(target_dir) :
        td = target_dir
    else:
        td = os.path.join(os.getcwd(), target_dir)

    if not os.path.isdir(td):
        print("{} is not a directory".format(td))
        sys.exit(1)

    if not os.path.exists(td):
        print("{} does not exist".format(td))
        sys.exit(1)

    return td

def get_config(config_fp):
    if not os.path.exists(config_fp):
        print("Configuration file {} doesn't exist!".format(config_fp))
        sys.exit(1)

    with open(config_fp, 'r') as cf:
        data = json.loads(cf.read())
        return data

def generate_user_data_type(target_dir, config, name):
    output_dir = os.path.join(target_dir, "output");
    os.mkdir(output_dir)

    udt = os.path.join(output_dir, "user_type.h");
    with open(udt, 'w') as udth:
        udth.write("#pragma once\n")
        udth.write("#include <ff/util/ntobject.h>\n")
        udth.write("#include <string>\n")

        if config["type"] == "mysql":
            udth.write("#include <ff/sql.h>\n")
        schema = config["schema"]
        ft = "typedef ff::util::ntobject<"
        for item in schema:
            if config["type"] == "csv":
                udth.write("define_nt({}, {});\n".format(item["name"], item["type"]))

            if config["type"] == "mysql":
                udth.write("define_column({}, {}, {}, \"{}\");\n".format(item["name"], item["col"], item["type"], item["colname"]))
            ft = ft+ item["name"] + ","
        ft = ft.strip(',')
        ft = ft + '> {}_item_t;\n'.format(name)
        udth.write(ft)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description='Generate plugins for support data sources. A part of Fidelius.')
    parser.add_argument('--name', help='plugin name');
    parser.add_argument('--target-dir', type=pathlib.Path, help='plugin output directory');
    parser.add_argument('--config', type=pathlib.Path, help='JSON configuration file');
    args = parser.parse_args()
    plugin_name = validate_identifier(args.name, "plugin name")
    conf = get_config(args.config)
    if conf.get("type") not in ("csv", "mysql"):
        raise ValueError(f"Invalid config type: {conf.get('type')!r}")
    if conf["type"] == "mysql":
        validate_table_or_col(conf.get("table_name"), "table_name")
    for item in conf.get("schema", []):
        validate_identifier(item.get("name"), "schema item name")
        validate_type(item.get("type"), "schema item type")
        if conf["type"] == "mysql":
            validate_identifier(item.get("col"), "schema item col")
            validate_table_or_col(item.get("colname"), "schema item colname")

    target_dir = check_target_dir(args.target_dir)
    target_dir = os.path.join(target_dir, plugin_name)
    if os.path.exists(target_dir):
        print("{} already exist!".format(target_dir))
        sys.exit(1)
    os.mkdir(target_dir)

    generate_user_data_type(target_dir, conf, plugin_name)

    generate_top_cmake(target_dir, args.name)
    generate_reader_file(target_dir, args.name, conf)
    # generate_parser_file(target_dir, args.name, conf)
    build_all(target_dir, conf)
