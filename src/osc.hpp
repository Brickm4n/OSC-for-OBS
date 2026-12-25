// osc.hpp - minimal OSC 1.0 message parsing/encoding for the OSC-for-OBS plugin
// Ported from the node-osc semantics used by the original Electron app.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace oscobs {

struct OscArg {
	enum class Type {
		Null,
		Int32,
		Float32,
		String,
		Blob,
		Int64,
		Double,
		Timetag,
		Bool,
	} type = Type::Null;

	int32_t i32 = 0;
	float f32 = 0.0f;
	int64_t i64 = 0;
	double f64 = 0.0;
	uint64_t timetag = 0;
	bool boolean = false;
	std::string str;
	std::vector<uint8_t> blob;

	static OscArg makeInt(int32_t v);
	static OscArg makeFloat(float v);
	static OscArg makeString(const std::string &v);
	static OscArg makeBool(bool v);
	static OscArg makeDouble(double v);
	static OscArg makeInt64(int64_t v);

	// True for OSC numeric type tags (i, f, h, d, t) - mirrors node-osc's
	// "typeof msg[n] === 'number'" (strings/bools are NOT numbers).
	bool isNumeric() const;
	bool isString() const;

	// JS-style loose numeric coercion: numbers convert directly, booleans
	// become 1/0, strings parse only when fully numeric ("1", " 2.5 ", "0x10"? no).
	// Returns false when the argument is not numerically meaningful.
	bool asDouble(double &out) const;
	// String coercion similar to JS String(value).
	std::string asString() const;

	// "off"/"on"/"true"/"false"/"0"/"1" style boolean parsing used by the
	// app's visibility commands (case-sensitive, like JavaScript ===).
	// Returns false when the argument does not map to a boolean.
	bool asToggle(bool &out) const;
};

struct OscMessage {
	std::string address;
	std::vector<OscArg> args;

	size_t argCount() const { return args.size(); }
	bool hasArg(size_t idx) const { return idx < args.size(); }
	const OscArg &arg(size_t idx) const;

	// JS-flavoured accessors (msg[0], msg[1], ...)
	bool argIsNumber(size_t idx) const;
	bool argIsString(size_t idx) const;
	std::string str(size_t idx, const std::string &def = std::string()) const;
	double num(size_t idx, double def = 0.0) const;
	int integer(size_t idx, int def = 0) const;

	// Split address on '/'. For "/scene/Wide" this yields ["", "scene", "Wide"],
	// matching JavaScript's address.split("/").
	std::vector<std::string> parts() const;
};

// Parse one UDP datagram. Handles OSC bundles (recursively) and returns every
// message contained within, in order.
std::vector<OscMessage> oscParse(const uint8_t *data, size_t size);

// Encode a single message into a datagram.
std::vector<uint8_t> oscEncode(const OscMessage &msg);

} // namespace oscobs