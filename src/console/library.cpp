#include "library.h"
#include "resources/panel.h"
#include "platform/native.h"
#include <sstream>

namespace x32 {
std::string encodeLibrary(const PresetLibrary& library) {
    std::ostringstream stream;
    stream<<"X32Rack Library 1\n";
    for (int bank=0;bank<3;++bank) for (int row=0;row<100;++row) {
        const auto& preset=library[bank][row];
        if (preset) stream<<"@ "<<bank<<' '<<row<<'\n'<<exportPreset(*preset,row);
    }
    return stream.str();
}
PresetLibrary decodeLibrary(const std::string& data) {
    PresetLibrary result{};
    std::istringstream input(data);
    std::string line,body;
    auto readLine = [&] {
        if (!std::getline(input, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    if (!readLine() || line!="X32Rack Library 1")
        throw std::runtime_error("Unknown library format.");
    int bank=-1,row=0;
    auto finish=[&] {
        if (bank>=0) result[bank][row]=std::make_shared<Preset>(importPreset(body,PresetBank(bank)));
        body.clear();
    };
    while (readLine()) {
        if (line.rfind("@ ",0)==0) {
            finish();
            std::istringstream address(line.substr(2));
            if (!(address>>bank>>row) || bank<0 || bank>=3 || row<0 || row>=100 || result[bank][row])
                throw std::runtime_error("Invalid library slot.");
        } else if (bank>=0) body+=line+"\n";
        else if (!line.empty()) throw std::runtime_error("Missing slot number.");
    }
    finish();
    return result;
}
const PresetLibrary& factoryLibrary() {
    static const auto bank=[] {
        auto module=GetModuleHandleW(nullptr);
        auto resource=FindResourceW(module,MAKEINTRESOURCEW(ID_FACTORY_PRESETS),RT_RCDATA);
        auto bytes=static_cast<const char*>(LockResource(LoadResource(module,resource)));
        if (!bytes) throw std::runtime_error("X32 factory library missing.");
        return decodeLibrary({bytes,SizeofResource(module,resource)});
    }();
    return bank;
}
}
