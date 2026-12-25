// osc.cpp - OSC 1.0 parser/encoder
#include "osc.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace oscobs {

namespace {

// ---- big-endian readers ----------------------------------------------------

uint32_t readU32BE(const uint8_t *p)
{
	return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

int64_t readI64BE(const uint8_t *p)
{
	return (int64_t(readU32BE(p)) << 32) | int64_t(readU32BE(p + 4));
}

float readF32BE(const uint8_t *p)
{
	uint32_t bits = readU32BE(p);
	float f;
	std::memcpy(&f, &bits, sizeof(f));
	return f;
}

double readF64BE(const uint8_t *p)
{
	uint64_t bits = (uint64_t(readU32BE(p)) << 32) | uint64_t(readU32BE(p + 4));
	double d;
	std::memcpy(&d, &bits, sizeof(d));
	return d;
}

void writeU32BE(std::vector<uint8_t> &buf, uint32_t v)
{
	buf.push_back(uint8_t(v >> 24));
	buf.push_back(uint8_t(v >> 16));
	buf.push_back(uint8_t(v >> 8));
	buf.push_back(uint8_t(v));
}

void writeI64BE(std::vector<uint8_t> &buf, int64_t v)
{
	writeU32BE(buf, uint32_t(uint64_t(v) >> 32));
	writeU32BE(buf, uint32_t(uint64_t(v)));
}

void writeF32BE(std::vector<uint8_t> &buf, float f)
{
	uint32_t bits;
	std::memcpy(&bits, &f, sizeof(bits));
	writeU32BE(buf, bits);
}

void writeF64BE(std::vector<uint8_t> &buf, double d)
{
	uint64_t bits;
	std::memcpy(&bits, &d, sizeof(bits));
	writeU32BE(buf, uint32_t(bits >> 32));
	writeU32BE(buf, uint32_t(bits));
}

// OSC strings: null-terminated, padded with zeros to a multiple of 4.
bool readOscString(const uint8_t *data, size_t size, size_t &pos, std::string &out)
{
	const size_t start = pos;
	while (pos < size && data[pos] != 0)
		++pos;
	if (pos >= size)
		return false; // no terminator within the buffer
	out.assign(reinterpret_cast<const char *>(data + start), pos - start);
	// skip zero padding to the next 4-byte boundary
	pos = start + ((pos - start) / 4 + 1) * 4;
	if (pos > size)
		pos = size;
	return true;
}

void writeOscString(std::vector<uint8_t> &buf, const std::string &s)
{
	buf.insert(buf.end(), s.begin(), s.end());
	buf.push_back(0);
	while (buf.size() % 4 != 0)
		buf.push_back(0);
}

bool parseMessage(const uint8_t *data, size_t size, size_t &pos, OscMessage &msg)
{
	if (!readOscString(data, size, pos, msg.address))
		return false;
	if (msg.address.empty() || msg.address[0] != '/')
		return false;

	std::string tags;
	if (!readOscString(data, size, pos, tags))
		return false;
	if (tags.empty() || tags[0] != ',')
		tags = "," + tags; // be lenient with malformed packets

	for (size_t i = 1; i < tags.size(); ++i) {
		const char t = tags[i];
		OscArg arg;
		switch (t) {
		case 'i': {
			if (pos + 4 > size)
				return false;
			arg.type = OscArg::Type::Int32;
			arg.i32 = int32_t(readU32BE(data + pos));
			pos += 4;
			break;
		}
		case 'f': {
			if (pos + 4 > size)
				return false;
			arg.type = OscArg::Type::Float32;
			arg.f32 = readF32BE(data + pos);
			pos += 4;
			break;
		}
		case 'h': {
			if (pos + 8 > size)
				return false;
			arg.type = OscArg::Type::Int64;
			arg.i64 = readI64BE(data + pos);
			pos += 8;
			break;
		}
		case 'd': {
			if (pos + 8 > size)
				return false;
			arg.type = OscArg::Type::Double;
			arg.f64 = readF64BE(data + pos);
			pos += 8;
			break;
		}
		case 't': {
			if (pos + 8 > size)
				return false;
			arg.type = OscArg::Type::Timetag;
			arg.timetag = uint64_t(readI64BE(data + pos));
			pos += 8;
			break;
		}
		case 's': {
			if (!readOscString(data, size, pos, arg.str))
				return false;
			arg.type = OscArg::Type::String;
			break;
		}
		case 'b': {
			if (pos + 4 > size)
				return false;
			uint32_t len = readU32BE(data + pos);
			pos += 4;
			if (len > size - pos)
				return false;
			arg.blob.assign(data + pos, data + pos + len);
			pos += len;
			pos = (pos + 3) & ~size_t(3); // pad to 4
			if (pos > size)
				return false;
			arg.type = OscArg::Type::Blob;
			break;
		}
		case 'T':
			arg.type = OscArg::Type::Bool;
			arg.boolean = true;
			break;
		case 'F':
			arg.type = OscArg::Type::Bool;
			arg.boolean = false;
			break;
		default:
			// unknown tag: skip it
			continue;
		}
		msg.args.push_back(std::move(arg));
	}
	return true;
}

void parsePacket(const uint8_t *data, size_t size, std::vector<OscMessage> &out)
{
	if (size < 8)
		return;
	// Bundle?
	if (std::memcmp(data, "#bundle", 7) == 0) {
		size_t pos = 8; // skip "#bundle\0"
		if (pos + 8 > size)
			return;
		pos += 8; // timetag (ignored, like node-osc's element dispatch)
		while (pos + 4 <= size) {
			uint32_t elementSize = readU32BE(data + pos);
			pos += 4;
			if (elementSize > size - pos)
				break;
			parsePacket(data + pos, elementSize, out);
			pos += elementSize;
		}
		return;
	}

	OscMessage msg;
	size_t pos = 0;
	if (parseMessage(data, size, pos, msg))
		out.push_back(std::move(msg));
}

// JS String(number) approximation: integers without decimal part, otherwise
// shortest round-trip-ish representation.
std::string numberToString(double v)
{
	if (std::isnan(v))
		return "NaN";
	if (std::isinf(v))
		return v > 0 ? "Infinity" : "-Infinity";
	if (v == std::floor(v) && std::fabs(v) < 1e15) {
		std::ostringstream ss;
		ss << int64_t(v);
		return ss.str();
	}
	std::ostringstream ss;
	ss << v;
	return ss.str();
}

// Strict JS Number()-style parse: entire (trimmed) string must be numeric.
bool jsNumberParse(const std::string &s, double &out)
{
	const char *begin = s.c_str();
	char *end = nullptr;
	// skip leading whitespace
	const char *p = begin;
	while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		++p;
	if (*p == 0)
		return false;
	out = std::strtod(p, &end);
	if (end == p)
		return false;
	// skip trailing whitespace
	const char *q = end;
	while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r')
		++q;
	return *q == 0;
}

} // namespace

// ---- OscArg ----------------------------------------------------------------

OscArg OscArg::makeInt(int32_t v)
{
	OscArg a;
	a.type = Type::Int32;
	a.i32 = v;
	return a;
}

OscArg OscArg::makeFloat(float v)
{
	OscArg a;
	a.type = Type::Float32;
	a.f32 = v;
	return a;
}

OscArg OscArg::makeString(const std::string &v)
{
	OscArg a;
	a.type = Type::String;
	a.str = v;
	return a;
}

OscArg OscArg::makeBool(bool v)
{
	OscArg a;
	a.type = Type::Bool;
	a.boolean = v;
	return a;
}

OscArg OscArg::makeDouble(double v)
{
	OscArg a;
	a.type = Type::Double;
	a.f64 = v;
	return a;
}

OscArg OscArg::makeInt64(int64_t v)
{
	OscArg a;
	a.type = Type::Int64;
	a.i64 = v;
	return a;
}

bool OscArg::isNumeric() const
{
	switch (type) {
	case Type::Int32:
	case Type::Float32:
	case Type::Int64:
	case Type::Double:
	case Type::Timetag:
		return true;
	default:
		return false;
	}
}

bool OscArg::isString() const { return type == Type::String; }

bool OscArg::asDouble(double &out) const
{
	switch (type) {
	case Type::Int32:
		out = i32;
		return true;
	case Type::Float32:
		out = f32;
		return true;
	case Type::Int64:
		out = double(i64);
		return true;
	case Type::Double:
		out = f64;
		return true;
	case Type::Timetag:
		out = double(timetag);
		return true;
	case Type::Bool:
		out = boolean ? 1.0 : 0.0;
		return true;
	case Type::String:
		return jsNumberParse(str, out);
	default:
		return false;
	}
}

std::string OscArg::asString() const
{
	switch (type) {
	case Type::String:
		return str;
	case Type::Int32:
		return std::to_string(i32);
	case Type::Int64:
		return std::to_string(i64);
	case Type::Float32:
		return numberToString(f32);
	case Type::Double:
		return numberToString(f64);
	case Type::Timetag:
		return std::to_string(timetag);
	case Type::Bool:
		return boolean ? "true" : "false";
	default:
		return std::string();
	}
}

bool OscArg::asToggle(bool &out) const
{
	switch (type) {
	case Type::Int32:
		if (i32 == 0) {
			out = false;
			return true;
		}
		if (i32 == 1) {
			out = true;
			return true;
		}
		return false;
	case Type::Float32:
		if (f32 == 0.0f) {
			out = false;
			return true;
		}
		if (f32 == 1.0f) {
			out = true;
			return true;
		}
		return false;
	case Type::Bool:
		out = boolean;
		return true;
	case Type::String: {
		// JavaScript strict comparisons used by the app: '0','off','false' and
		// '1','on','true' (case-sensitive)
		if (str == "0" || str == "off" || str == "false") {
			out = false;
			return true;
		}
		if (str == "1" || str == "on" || str == "true") {
			out = true;
			return true;
		}
		double d;
		if (jsNumberParse(str, d)) {
			if (d == 0.0) {
				out = false;
				return true;
			}
			if (d == 1.0) {
				out = true;
				return true;
			}
		}
		return false;
	}
	default: {
		double d;
		if (asDouble(d)) {
			if (d == 0.0) {
				out = false;
				return true;
			}
			if (d == 1.0) {
				out = true;
				return true;
			}
		}
		return false;
	}
	}
}

// ---- OscMessage ------------------------------------------------------------

const OscArg &OscMessage::arg(size_t idx) const
{
	static const OscArg nullArg;
	return idx < args.size() ? args[idx] : nullArg;
}

bool OscMessage::argIsNumber(size_t idx) const { return hasArg(idx) && args[idx].isNumeric(); }
bool OscMessage::argIsString(size_t idx) const { return hasArg(idx) && args[idx].isString(); }

std::string OscMessage::str(size_t idx, const std::string &def) const
{
	return hasArg(idx) ? args[idx].asString() : def;
}

double OscMessage::num(size_t idx, double def) const
{
	double d;
	return (hasArg(idx) && args[idx].asDouble(d)) ? d : def;
}

int OscMessage::integer(size_t idx, int def) const
{
	double d;
	if (!hasArg(idx) || !args[idx].asDouble(d))
		return def;
	return int(std::floor(d));
}

std::vector<std::string> OscMessage::parts() const
{
	std::vector<std::string> out;
	std::string cur;
	for (char c : address) {
		if (c == '/') {
			out.push_back(cur);
			cur.clear();
		} else {
			cur.push_back(c);
		}
	}
	out.push_back(cur);
	return out;
}

// ---- parse / encode ---------------------------------------------------------

std::vector<OscMessage> oscParse(const uint8_t *data, size_t size)
{
	std::vector<OscMessage> out;
	parsePacket(data, size, out);
	return out;
}

std::vector<uint8_t> oscEncode(const OscMessage &msg)
{
	std::vector<uint8_t> buf;
	writeOscString(buf, msg.address);

	std::string tags = ",";
	for (const OscArg &a : msg.args) {
		switch (a.type) {
		case OscArg::Type::Int32:
			tags += 'i';
			break;
		case OscArg::Type::Float32:
			tags += 'f';
			break;
		case OscArg::Type::Int64:
			tags += 'h';
			break;
		case OscArg::Type::Double:
			tags += 'd';
			break;
		case OscArg::Type::Timetag:
			tags += 't';
			break;
		case OscArg::Type::String:
			tags += 's';
			break;
		case OscArg::Type::Blob:
			tags += 'b';
			break;
		case OscArg::Type::Bool:
			tags += a.boolean ? 'T' : 'F';
			break;
		default:
			continue;
		}
	}
	writeOscString(buf, tags);

	for (const OscArg &a : msg.args) {
		switch (a.type) {
		case OscArg::Type::Int32:
			writeU32BE(buf, uint32_t(a.i32));
			break;
		case OscArg::Type::Float32:
			writeF32BE(buf, a.f32);
			break;
		case OscArg::Type::Int64:
			writeI64BE(buf, a.i64);
			break;
		case OscArg::Type::Double:
			writeF64BE(buf, a.f64);
			break;
		case OscArg::Type::Timetag:
			writeI64BE(buf, int64_t(a.timetag));
			break;
		case OscArg::Type::String:
			writeOscString(buf, a.str);
			break;
		case OscArg::Type::Blob: {
			writeU32BE(buf, uint32_t(a.blob.size()));
			buf.insert(buf.end(), a.blob.begin(), a.blob.end());
			while (buf.size() % 4 != 0)
				buf.push_back(0);
			break;
		}
		default:
			break;
		}
	}
	return buf;
}

} // namespace oscobs