#define PY_SSIZE_T_CLEAN
#ifdef __APPLE__
#include <Python/Python.h>
#else
#include <Python.h>
#endif
#include "room_voice.h"
#include "../third_party/json.hpp"
#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
using json = nlohmann::json;
using std::string;
using std::vector;

namespace {
void put(char * err, int32_t n, const string & s) { if (err && n > 0) { strncpy(err, s.c_str(), (size_t) n - 1); err[n - 1] = 0; } }

vector<uint32_t> decode(const string & s) {
    vector<uint32_t> o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        uint32_t v = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
        for (int k = 1; k < n && i + k < s.size(); ++k) v = v << 6 | ((unsigned char) s[i + k] & 63);
        o.push_back(v); i += n;
    }
    return o;
}
void add(string & o, uint32_t c) { if (c < 0x80) o += (char) c; else { o += (char) (0xC0 | c >> 6); o += (char) (0x80 | (c & 63)); } }

// CATT (Apache-2.0) numbers its letters and marks in this order.
const uint32_t LETTERS[] = {' ', 0x634, 0x624, 0x621, 0x630, 0x625, 0x623, 0x627, 0x636, 0x639, 0x62D, 0x635, 0x637, 0x649, 0x638, 0x628, 0x62F, 0x641, 0x63A, 0x647, 0x62C,
                            0x643, 0x644, 0x645, 0x646, 0x629, 0x642, 0x631, 0x633, 0x62A, 0x62B, 0x648, 0x62E, 0x64A, 0x632, 0x622, 0x626};
const uint32_t FA = 0x64E, DA = 0x64F, KA = 0x650, FN = 0x64B, DN = 0x64C, KN = 0x64D, SH = 0x651, SU = 0x652;
const uint32_t MARKS[][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {SH, DA}, {SH, DN}, {SH, FA}, {SH, FN}, {SH, KA}, {SH, KN}, {FN, 0}, {KN, 0}, {DN, 0}, {FA, 0}, {KA, 0}, {SU, 0}, {DA, 0}, {SH, 0}};
}

struct room_voice {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "room"};
    std::unique_ptr<Ort::Session> sound, encoder, decoder;
    Ort::MemoryInfo cpu = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    json meta;
    PyObject * run = nullptr;
    vector<string> inputs;

    void open(const string & models, const string & scripts, const char * home) {
        Ort::SessionOptions o;
        o.SetIntraOpNumThreads(2);
        o.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        auto load = [&](const char * f) { return std::make_unique<Ort::Session>(env, (models + "/" + f).c_str(), o); };
        sound = load("voice.onnx"); encoder = load("marks-encoder.onnx"); decoder = load("marks-decoder.onnx");
        std::ifstream(models + "/voice.json") >> meta;
        Ort::AllocatorWithDefaultOptions a;
        for (size_t i = 0; i < sound->GetInputCount(); ++i) inputs.push_back(sound->GetInputNameAllocated(i, a).get());

        if (!Py_IsInitialized()) {
            PyPreConfig pre; PyPreConfig_InitIsolatedConfig(&pre); pre.utf8_mode = 1;
            PyStatus s = Py_PreInitialize(&pre);
            if (PyStatus_Exception(s)) throw std::runtime_error("python preinit");
            PyConfig c; PyConfig_InitIsolatedConfig(&c);
            c.write_bytecode = 0; c.buffered_stdio = 0; c.install_signal_handlers = 0;
            if (home) s = PyConfig_SetBytesString(&c, &c.home, home);
            if (!PyStatus_Exception(s)) s = Py_InitializeFromConfig(&c);
            const string why = s.err_msg ? s.err_msg : "";
            PyConfig_Clear(&c);
            if (PyStatus_Exception(s)) throw std::runtime_error("python: " + why);
            PyEval_SaveThread();
        }
        gil g;
        PyObject * path = PySys_GetObject("path"), * dir = PyUnicode_FromString(scripts.c_str());
        PyList_Insert(path, 0, dir); Py_DECREF(dir);
        PyObject * m = PyImport_ImportModule("room_text");
        if (!m) throw std::runtime_error("scripts: " + trouble());
        run = PyObject_GetAttrString(m, "run"); Py_DECREF(m);
    }
    struct gil { PyGILState_STATE s = PyGILState_Ensure(); ~gil() { PyGILState_Release(s); } };
    static string trouble() {
        PyObject * t, * v, * b; PyErr_Fetch(&t, &v, &b);
        PyObject * s = v ? PyObject_Str(v) : nullptr; string o = s ? PyUnicode_AsUTF8(s) : "unknown";
        Py_XDECREF(s); Py_XDECREF(t); Py_XDECREF(v); Py_XDECREF(b); return o;
    }
    json ask(const json & q) {
        gil g;
        PyObject * r = PyObject_CallFunction(run, "s", q.dump().c_str());
        if (!r) throw std::runtime_error("front end: " + trouble());
        json j = json::parse(PyUnicode_AsUTF8(r)); Py_DECREF(r);
        if (j.contains("error")) throw std::runtime_error("front end: " + j["error"].get<string>());
        return j;
    }

    template <class T> Ort::Value tensor(vector<T> & v, vector<int64_t> shape) { return Ort::Value::CreateTensor<T>(cpu, v.data(), v.size(), shape.data(), shape.size()); }
    static std::unique_ptr<bool[]> mask(size_t q, size_t k, bool forward) {
        std::unique_ptr<bool[]> m(new bool[q * k]);
        for (size_t i = 0; i < q; ++i) for (size_t j = 0; j < k; ++j) m[i * k + j] = !forward || j <= i;
        return m;
    }
    string marks(const string & text) {
        vector<int64_t> src = {1}; vector<uint32_t> letters;
        for (uint32_t c : decode(text)) {
            if (c == 0x640 || (c >= 0x64B && c <= 0x652) || c == 0x671) continue;
            auto at = std::find(std::begin(LETTERS), std::end(LETTERS), c);
            if (at == std::end(LETTERS)) { c = ' '; at = LETTERS; }
            if (c == ' ' && (letters.empty() || letters.back() == ' ')) continue;
            letters.push_back(c); src.push_back(3 + (at - LETTERS));
        }
        while (!letters.empty() && letters.back() == ' ') { letters.pop_back(); src.pop_back(); }
        if (letters.empty()) return text;
        src.push_back(2);
        const size_t n = src.size();
        auto bools = [&](std::unique_ptr<bool[]> & m, size_t q, size_t k) { int64_t s[] = {1, 1, (int64_t) q, (int64_t) k}; return Ort::Value::CreateTensor<bool>(cpu, m.get(), q * k, s, 4); };
        auto all = mask(n, n, false);
        const char * en[] = {"src", "src_mask"};
        Ort::AllocatorWithDefaultOptions a;
        auto eo = encoder->GetOutputNameAllocated(0, a), dout = decoder->GetOutputNameAllocated(0, a);
        const char * eon[] = {eo.get()}, * don[] = {dout.get()};
        Ort::Value ei[] = {tensor(src, {1, (int64_t) n}), bools(all, n, n)};
        auto enc = encoder->Run({}, en, ei, 2, eon, 1);
        auto eshape = enc[0].GetTensorTypeAndShapeInfo().GetShape();
        vector<int64_t> trg = {1};
        for (size_t i = 0; i + 1 < n; ++i) {
            const size_t t = trg.size();
            auto tm = mask(t, t, true), sm = mask(t, n, false);
            const char * dn[] = {"trg", "enc_src", "trg_mask", "src_trg_mask"};
            Ort::Value di[] = {tensor(trg, {1, (int64_t) t}), Ort::Value::CreateTensor<float>(cpu, enc[0].GetTensorMutableData<float>(), enc[0].GetTensorTypeAndShapeInfo().GetElementCount(), eshape.data(), eshape.size()),
                               bools(tm, t, t), bools(sm, t, n)};
            auto out = decoder->Run({}, dn, di, 4, don, 1);
            const auto shape = out[0].GetTensorTypeAndShapeInfo().GetShape();
            const int64_t width = shape.back();
            const float * p = out[0].GetTensorData<float>() + (t - 1) * (size_t) width;
            int64_t best = std::max_element(p, p + width) - p;
            trg.push_back(src[t] == 3 ? 3 : best);
        }
        string o;
        for (size_t i = 0; i < letters.size(); ++i) {
            add(o, letters[i]);
            const int64_t m = i + 1 < trg.size() ? trg[i + 1] : 3;
            if (letters[i] != ' ' && m > 2 && m < 18) for (uint32_t c : MARKS[m]) if (c) add(o, c);
        }
        return o;
    }

    vector<float> utter(const json & one, float speed, bool last) {
        vector<int64_t> ids = one[0], stress = one[1];
        auto names = meta.at("voices").get<vector<string>>();
        vector<int64_t> who = {std::find(names.begin(), names.end(), "lv_female") - names.begin()};
        if (who[0] == (int64_t) names.size()) throw std::runtime_error("voice missing");
        vector<float> sp = {speed}, pr = {1.f}, ps = {0.f};
        const int64_t n = (int64_t) ids.size();
        vector<const char *> in; vector<Ort::Value> v;
        for (auto & name : inputs) {
            if (name == "tokens") v.push_back(tensor(ids, {1, n}));
            else if (name == "stress") v.push_back(tensor(stress, {1, n}));
            else if (name == "voice") v.push_back(tensor(who, {1}));
            else if (name == "speed") v.push_back(tensor(sp, {1}));
            else if (name == "pitch_range") v.push_back(tensor(pr, {1}));
            else if (name == "pitch_shift") v.push_back(tensor(ps, {1}));
            else throw std::runtime_error("unknown input " + name);
            in.push_back(name.c_str());
        }
        const char * out[] = {"audio", "durations"};
        auto r = sound->Run({}, in.data(), v.data(), v.size(), out, 2);
        const size_t count = r[0].GetTensorTypeAndShapeInfo().GetElementCount();
        const float * p = r[0].GetTensorData<float>();
        vector<float> wave(p, p + count);
        double end;
        if (r[1].GetTensorTypeAndShapeInfo().GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) end = r[1].GetTensorData<float>()[n - 1];
        else end = (double) r[1].GetTensorData<int64_t>()[n - 1];
        // Silence after a sentence is capped, with a short fade at the cut.
        const double rate = meta.value("sample_rate", 24000), keep = last ? meta.value("pause_end", 0.3) : meta.value("pause_between", 0.5);
        const long extra = (long) (end * meta.value("hop", 256)) - (long) (keep * rate);
        if (extra > 0 && extra < (long) wave.size()) {
            wave.resize(wave.size() - (size_t) extra);
            const size_t fade = std::min(wave.size(), (size_t) (0.02 * rate));
            for (size_t i = 0; i < fade; ++i) wave[wave.size() - 1 - i] *= (float) i / (float) fade;
        }
        return wave;
    }
    vector<float> speak(const string & text, float speed) {
        json q = {{"text", text}, {"max_tokens", meta.value("max_tokens", 512)}}, r;
        for (int k = 0; k < 4; ++k) { // new phrases can show up after a long one is split
            r = ask(q);
            if (!r.contains("need")) break;
            for (auto & p : r["need"]) q["marks"][p.get<string>()] = marks(p);
        }
        if (!r.contains("say")) throw std::runtime_error("vowel marks");
        vector<float> all;
        for (size_t i = 0; i < r["say"].size(); ++i) { auto w = utter(r["say"][i], speed, i + 1 == r["say"].size()); all.insert(all.end(), w.begin(), w.end()); }
        float gain = 1, peak = 0;
        if (meta.contains("voice_gain")) gain = meta["voice_gain"].value("lv_female", 1.f);
        for (float & x : all) { x *= gain; peak = std::max(peak, std::fabs(x)); }
        if (peak > 0.99f) for (float & x : all) x *= 0.99f / peak;
        return all;
    }
    ~room_voice() { if (run) { gil g; Py_DECREF(run); } }
};

room_voice * room_voice_open(const char * models, const char * scripts, const char * home, char * err, int32_t n) {
    std::unique_ptr<room_voice> v;
    try { v = std::make_unique<room_voice>(); v->open(models, scripts, home); return v.release(); }
    catch (const std::exception & e) { put(err, n, e.what()); return nullptr; }
}
void room_voice_close(room_voice * v) { delete v; }
float * room_voice_speak(room_voice * v, const char * utf8, float speed, int32_t * count, char * err, int32_t n) {
    *count = 0;
    try {
        auto w = v->speak(utf8, std::clamp(speed, 0.7f, 1.4f));
        if (w.empty()) { put(err, n, "nothing to say"); return nullptr; }
        float * o = (float *) malloc(w.size() * sizeof(float));
        memcpy(o, w.data(), w.size() * sizeof(float)); *count = (int32_t) w.size();
        return o;
    } catch (const std::exception & e) { put(err, n, e.what()); return nullptr; }
}
void room_voice_free(float * s) { free(s); }
char * room_voice_marks(room_voice * v, const char * t) { try { return strdup(v->marks(t).c_str()); } catch (...) { return strdup(""); } }
