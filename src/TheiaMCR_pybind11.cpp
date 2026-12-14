#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "TheiaMCR.h"

namespace py = pybind11;

namespace {
// Serial port backed by a Python object with the pyserial interface used by the Python TheiaMCR module:
// write(bytes) -> int, read(size) -> bytes, in_waiting, close().  Lets tests run the C++ library against an
// in-memory board simulator (tests/board_simulator.py MockSerial) without a real or virtual com port.
class PySerialPort : public ISerialPort {
public:
    explicit PySerialPort(py::object obj) : obj(std::move(obj)) {}
    ~PySerialPort() override {
        py::gil_scoped_acquire gil;
        obj = py::object();
    }

    bool open(const std::string&, int = 115200) override {
        py::gil_scoped_acquire gil;
        if (py::hasattr(obj, "is_open")) {
            try { obj.attr("is_open") = true; } catch (const py::error_already_set&) {}
        }
        opened = true;
        return true;
    }
    void close() override {
        py::gil_scoped_acquire gil;
        if (opened && py::hasattr(obj, "close")) obj.attr("close")();
        opened = false;
    }
    bool isOpen() const override { return opened; }

    int write(const std::vector<uint8_t>& data) override {
        if (!opened) return -1;
        py::gil_scoped_acquire gil;
        py::bytes b(reinterpret_cast<const char*>(data.data()), data.size());
        py::object n = obj.attr("write")(b);
        return n.is_none() ? static_cast<int>(data.size()) : n.cast<int>();
    }
    int read(std::vector<uint8_t>& data, size_t maxLen, int = 500) override {
        data.clear();
        if (!opened) return -1;
        py::gil_scoped_acquire gil;
        std::string s = obj.attr("read")(maxLen).cast<py::bytes>();
        data.assign(s.begin(), s.end());
        return static_cast<int>(data.size());
    }
    int inWaiting() override {
        if (!opened) return -1;
        py::gil_scoped_acquire gil;
        return obj.attr("in_waiting").cast<int>();
    }

private:
    py::object obj;
    bool opened = false;
};
} // anonymous namespace

PYBIND11_MODULE(TheiaMCR_py, m) {
    m.doc() = "TheiaMCR C++ Python Bindings (Native pybind11 Module)";

    py::class_<TheiaMCR::Motor>(m, "Motor")
        .def_readwrite("motorID", &TheiaMCR::Motor::motorID)
        .def_readwrite("currentStep", &TheiaMCR::Motor::currentStep)
        .def_readwrite("maxSteps", &TheiaMCR::Motor::maxSteps)
        .def_readwrite("PIStep", &TheiaMCR::Motor::PIStep)
        .def_readwrite("currentSpeed", &TheiaMCR::Motor::currentSpeed)
        .def_readwrite("homingSpeed", &TheiaMCR::Motor::homingSpeed)
        .def_readwrite("initialized", &TheiaMCR::Motor::initialized)
        .def_readwrite("respectLimits", &TheiaMCR::Motor::respectLimits)
        .def_readwrite("PISide", &TheiaMCR::Motor::PISide)
        .def("moveAbs", &TheiaMCR::Motor::moveAbs, py::arg("steps"), py::arg("speed") = 0)
        .def("moveRel", &TheiaMCR::Motor::moveRel, py::arg("steps"), py::arg("speed") = 0, py::arg("correctForBL") = true)
        .def("home", &TheiaMCR::Motor::home)
        .def("setMotorSpeed", &TheiaMCR::Motor::setMotorSpeed, py::arg("speed"))
        .def("setHomingSpeed", &TheiaMCR::Motor::setHomingSpeed, py::arg("speed"))
        .def("setRespectLimits", &TheiaMCR::Motor::setRespectLimits, py::arg("state"))
        .def("state", &TheiaMCR::Motor::state, py::arg("state"))
        .def("readMotorSetup", &TheiaMCR::Motor::readMotorSetup)
        .def("writeMotorSetup", &TheiaMCR::Motor::writeMotorSetup,
             py::arg("useWideFarStop"), py::arg("useTeleNearStop"),
             py::arg("maxSteps"), py::arg("minSpeed"), py::arg("maxSpeed"));

    py::class_<TheiaMCR::MCRControl>(m, "MCRControl")
        .def(py::init([](const std::string& serialPortName,
                         bool moduleDebugLevel,
                         bool communicationDebugLevel,
                         bool logFiles) {
                return std::make_unique<TheiaMCR::MCRControl>(
                    serialPortName, logFiles, moduleDebugLevel, communicationDebugLevel);
             }),
             py::arg("serialPortName"),
             py::arg("moduleDebugLevel") = false,
             py::arg("communicationDebugLevel") = false,
             py::arg("logFiles") = true)
        .def_static("withSerialPort",
             [](py::object serialPort, const std::string& serialPortName,
                bool moduleDebugLevel, bool communicationDebugLevel, bool logFiles) {
                return std::make_unique<TheiaMCR::MCRControl>(
                    std::make_unique<PySerialPort>(std::move(serialPort)), serialPortName,
                    logFiles, moduleDebugLevel, communicationDebugLevel);
             },
             py::arg("serialPort"),
             py::arg("serialPortName") = "MOCK",
             py::arg("moduleDebugLevel") = false,
             py::arg("communicationDebugLevel") = false,
             py::arg("logFiles") = false,
             "Create an MCRControl that uses a Python serial port object (write/read/in_waiting/close), "
             "e.g. tests/board_simulator.py MockSerial, instead of an OS com port.")
        .def_property_readonly("boardInitialized", &TheiaMCR::MCRControl::isInitialized)
        .def_property_readonly("MCRInitialized", &TheiaMCR::MCRControl::isInitialized)
        .def("isInitialized", &TheiaMCR::MCRControl::isInitialized)
        .def("readFWRevision", &TheiaMCR::MCRControl::readFWRevision)
        .def("readBoardSN", &TheiaMCR::MCRControl::readBoardSN)
        .def_readonly("focus", &TheiaMCR::MCRControl::focus)
        .def_readonly("zoom", &TheiaMCR::MCRControl::zoom)
        .def_readonly("iris", &TheiaMCR::MCRControl::iris)
        .def_readonly("IRC", &TheiaMCR::MCRControl::IRC)
        .def("checkBoardCommunication", &TheiaMCR::MCRControl::checkBoardCommunication)
        .def("close", &TheiaMCR::MCRControl::close)
        .def("closeLogFiles", &TheiaMCR::MCRControl::closeLogFiles)
        .def("focusInit", &TheiaMCR::MCRControl::focusInit, py::arg("steps"), py::arg("pi"), py::arg("move") = true, py::arg("accel") = 0, py::arg("homingSpeed") = -1)
        .def("zoomInit", &TheiaMCR::MCRControl::zoomInit, py::arg("steps"), py::arg("pi"), py::arg("move") = true, py::arg("accel") = 0, py::arg("homingSpeed") = -1)
        .def("irisInit", &TheiaMCR::MCRControl::irisInit, py::arg("steps"), py::arg("move") = true, py::arg("homingSpeed") = -1)
        .def("IRCInit", &TheiaMCR::MCRControl::IRCInit)
        .def_static("setLogLevel", &TheiaMCR::MCRControl::setLogLevel, py::arg("level"),
            "Set library log level: 0=off 1=error 2=warn 3=info 4=debug 5=trace(comm)");

    // Module-level convenience function
    m.def("setLogLevel", &TheiaMCR::MCRControl::setLogLevel, py::arg("level"),
        "Set library log level: 0=off 1=error 2=warn 3=info 4=debug 5=trace(comm)");

    // Module revision string (matches Python MCR_REVISION)
    m.attr("MCR_REVISION") = TheiaMCR::MCR_REVISION;
}
