// SPDX-License-Identifier: Apache-2.0
// Data tables: CSV with typed columns (ADR-1153).
#include "gamut/gameplay/data_table.hpp"

#include <doctest.h>

#include <ostream> // doctest prints std::string_view through operator<< (MSVC needs the full stream)
#include <string>

using namespace gamut;
using namespace gamut::gameplay;

namespace {

DataTable parse_ok(std::string_view text) {
    auto r = parse_data_table(text, "items.vtable");
    if (!r) FAIL(r.error().message);
    return std::move(*r);
}

std::string error_of(std::string_view text) {
    auto r = parse_data_table(text, "items.vtable");
    REQUIRE_FALSE(r);
    return r.error().message;
}

} // namespace

TEST_CASE("data table: typed columns, keys and values") {
    const DataTable t = parse_ok("\xEF\xBB\xBFid,name,damage:int,speed:number,two_handed:bool,icon:asset\r\n"
                                 "sword,Short Sword,12,1.5,false,textures/icons/sword.png\r\n"
                                 "axe,\"Battle Axe, heavy\",+20,-0.8,YES,\r\n"
                                 "\r\n"
                                 "dagger,,,,,\r\n");
    REQUIRE(t.columns.size() == 6);
    CHECK(t.columns[0] == DataColumn{"id", DataType::String});
    CHECK(t.columns[2].type == DataType::Int);
    CHECK(t.columns[3].type == DataType::Number);
    CHECK(t.columns[4].type == DataType::Bool);
    CHECK(t.columns[5].type == DataType::Asset);
    REQUIRE(t.rows.size() == 3); // the blank line is skipped
    CHECK(t.column("speed") == 3);
    CHECK(t.column("nope") == DataTable::npos);
    CHECK(t.row("axe") == 1);
    CHECK(t.row("bow") == DataTable::npos);
    REQUIRE(t.find("axe"));
    CHECK(t.find("axe")->cells[1] == "Battle Axe, heavy");
    CHECK(std::get<std::int64_t>(t.value(1, 2)) == 20);
    CHECK(std::get<double>(t.value(1, 3)) == doctest::Approx(-0.8));
    CHECK(std::get<bool>(t.value(1, 4)));
    CHECK(std::get<std::string>(t.value(0, 5)) == "textures/icons/sword.png");
    // Empty cells are the column default.
    CHECK(std::get<std::int64_t>(t.value(2, 2)) == 0);
    CHECK(std::get<double>(t.value(2, 3)) == 0.0);
    CHECK_FALSE(std::get<bool>(t.value(2, 4)));
    CHECK(std::get<std::string>(t.value(2, 1)).empty());
    CHECK(t.problems().empty());
}

TEST_CASE("data table: write round-trips quotes, line breaks and types") {
    DataTable t;
    t.columns = {{"id", DataType::String}, {"text", DataType::String}, {"hp", DataType::Int}};
    t.rows = {DataRow{{"a", "plain", "1"}}, DataRow{{"b", "say \"hi\", then\nleave", "-3"}}, DataRow{{"c", " padded ", ""}}};
    t.reindex();
    const std::string csv = write_data_table(t);
    CHECK(csv.starts_with("id,text,hp:int\n"));
    CHECK(csv.find("\"say \"\"hi\"\", then\nleave\"") != std::string::npos);
    const DataTable back = parse_ok(csv);
    CHECK(back == t);
    CHECK(back.find("c")->cells[1] == " padded ");

    // A one-column table with an empty key would be a blank line; it is quoted (and invalid).
    DataTable one;
    one.columns = {{"id", DataType::String}};
    one.rows = {DataRow{{""}}};
    CHECK(write_data_table(one) == "id\n\"\"\n");
    CHECK_FALSE(parse_data_table(write_data_table(one)));
}

TEST_CASE("data table: errors name the file line") {
    CHECK(error_of("") == "items.vtable:1: the table has no header line");
    CHECK(parse_data_table("id,hp:float,n:integer,b:boolean\na,1.5,2,true\n"));
    CHECK(error_of("id,hp:colour\n").find("unknown type 'colour'") != std::string::npos);
    CHECK(error_of("id,hp:int\na,ten\n") == "items.vtable:2: hp expects a whole number, got 'ten'");
    CHECK(error_of("id,hp:int\na,1.5\n").find("whole number") != std::string::npos);
    CHECK(error_of("id,f:number\na,nan\n").find("expects a number") != std::string::npos);
    CHECK(error_of("id,b:bool\na,maybe\n").find("true or false") != std::string::npos);
    CHECK(error_of("id,icon:asset\na,../secret.png\n").find("asset path") != std::string::npos);
    CHECK(error_of("id,icon:asset\na,C:/x.png\n").find("asset path") != std::string::npos);
    CHECK(error_of("id,hp\na,1,2\n") == "items.vtable:2: 3 cells, but the header has 2 columns");
    CHECK(error_of("id,hp\na,1\na,2\n") == "items.vtable:3: key 'a' is already used on line 2");
    CHECK(error_of("id,hp\n,1\n").find("key ('id') is empty") != std::string::npos);
    CHECK(error_of("id:int,hp\n1,2\n").find("must be a string column") != std::string::npos);
    CHECK(error_of("id,max hp\n").find("letters, digits and _") != std::string::npos);
    CHECK(error_of("id,hp,hp\n").find("appears twice") != std::string::npos);
    // A quoted line break moves the following rows down a line.
    CHECK(error_of("id,note,hp:int\na,\"two\nlines\",1\nb,x,bad\n") == "items.vtable:4: hp expects a whole number, got 'bad'");
    // CSV syntax.
    CHECK(error_of("id,note\na,\"open\n") == "items.vtable:2: a quoted cell is not closed");
    CHECK(error_of("id,note\na,x\"y\n").find("quote inside an unquoted cell") != std::string::npos);
    CHECK(error_of("id,note\na,\"x\"y\n").find("text after a closing quote") != std::string::npos);
}

TEST_CASE("data table: names and types") {
    CHECK(is_data_column_name("damage"));
    CHECK(is_data_column_name("_x2"));
    CHECK_FALSE(is_data_column_name("2x"));
    CHECK_FALSE(is_data_column_name(""));
    CHECK_FALSE(is_data_column_name("a-b"));
    for (const DataType t : {DataType::String, DataType::Int, DataType::Number, DataType::Bool, DataType::Asset})
        CHECK(parse_data_type(to_string(t)) == t);
    CHECK_FALSE(parse_data_type("vector"));
    CHECK(check_data_cell(DataType::Int, ""));
    CHECK(check_data_cell(DataType::Asset, "audio/sfx/hit.wav"));
    CHECK(std::get<bool>(data_value(DataType::Bool, "No")) == false);
    CHECK(std::get<bool>(data_value(DataType::Bool, "1")) == true);
}
