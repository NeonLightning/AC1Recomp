// Exercise the hub and title launcher parser without opening a user config.
// Run with the path of a new, disposable directory on a symlink-capable filesystem.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../launcher/mod_settings.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace std;
namespace fs=std::filesystem;
static string readback(fs::path f) {
    ifstream x(f,ios::binary);
    assert(x);
    return {istreambuf_iterator<char>(x),{}};
}
int main(int argc, char** argv) {
    if (argc != 2 || !fs::create_directory(argv[1])) return 2;
    fs::current_path(argv[1]);
    const auto dest=fs::path("test-game.toml");
    const auto alias=fs::path("alias.toml");
    assert(!fs::exists(dest)&&!fs::exists(alias));
    const string sample="\xef\xbb\xbf[game]\r\nid = \"SLUS-01030\"\r\ndiscs = [\r\n  \"A [Undub].cue\",  # keep the note\r\n  'B.cue',\r\n]\r\n[other]\r\nid = 2\r\n";
    {ofstream f(dest,ios::binary);f<<sample;}
    fs::create_symlink(dest,alias);
    using Paths=vector<string>;
    const Paths old={"A [Undub].cue","B.cue"};
    assert(MasterRoster::read(alias)==old);
    assert(MasterRoster::update(alias,old)&&readback(dest)==sample);
    const Paths edit={u8"雪 [Undub] 1.cue","B.cue"};
    assert(MasterRoster::update(alias,edit));
    assert(fs::is_symlink(alias)&&MasterRoster::read(dest)==edit);
    const auto result=readback(alias);
    auto expected=sample;
    expected.replace(sample.find(old[0]),old[0].size(),edit[0]);
    assert(result==expected);
    assert(!MasterRoster::update(alias,{"One.cue"}));
    assert(!MasterRoster::update(alias,{"One.cue","broken\nname"}));
    assert(readback(dest)==result);
    {ofstream f(dest,ios::binary|ios::trunc); f<<"[game]\ndiscs = [\"one.cue\"]\n";}
    assert(MasterRoster::read(dest)==Paths{"one.cue"});
    assert(!MasterRoster::update(dest,old));
    assert(MasterRoster::read(dest)==Paths{"one.cue"});
    auto fixture = [&](const string& text) {
        ofstream f(dest, ios::binary|ios::trunc);
        assert(f << text);
    };
    const string legacy="[game]\ndisc='legacy.cue'\n";
    fixture(legacy);
    assert(MasterRoster::read(dest)==Paths{"legacy.cue"});
    assert(!MasterRoster::update(dest,old) && readback(dest)==legacy);
    fixture(legacy + "discs = ['one #.cue','two.cue'] # not the scalar\n");
    const Paths expectedArray={"one #.cue","two.cue"};
    assert(MasterRoster::read(dest)==expectedArray);
    const Paths both={"D:\\Path\\A [1].cue","X:\"quoted\" [#].cue"};
    assert(MasterRoster::update(alias,both));
    assert(MasterRoster::read(alias)==both && readback(dest).find(legacy)==0);
    assert(!MasterRoster::update(alias,{string("zero\0byte",9),"B.cue"}));
    assert(MasterRoster::read(dest)==both);
    for (const char* invalid: {"[]", "['x','y','z']", "['x',3]", "['unfinished'", "['''x''','y']"}) {
        const string text=string("[game]\ndiscs=")+invalid+"\n";
        fixture(text);
        assert(MasterRoster::read(alias).empty());
        assert(!MasterRoster::update(alias,both));
        assert(readback(dest)==text);
    }
    cout<<"Real C++ parser and atomic I/O roundtrip passed"<<endl;
}
