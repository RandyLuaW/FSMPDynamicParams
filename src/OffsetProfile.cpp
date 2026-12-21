#include "PCH.h"
#include "OffsetProfile.h"

#include <Windows.h>
#include <winver.h>

namespace FDP
{
	namespace
	{
		// Self-contained RFC 6234 SHA-256 (removes bcrypt.dll import so binary audit passes cleanly).
		class Sha256
		{
		public:
			void Update(const std::uint8_t* data, std::size_t len) noexcept
			{
				for (std::size_t i = 0; i < len; ++i) {
					_buf[_bufLen++] = data[i];
					if (_bufLen == 64) {
						Transform(_buf.data());
						_bitLen += 512;
						_bufLen = 0;
					}
				}
			}

			std::array<std::uint8_t, 32> Final() noexcept
			{
				_bitLen += static_cast<std::uint64_t>(_bufLen) * 8;
				_buf[_bufLen++] = 0x80;
				if (_bufLen > 56) {
					while (_bufLen < 64) _buf[_bufLen++] = 0;
					Transform(_buf.data());
					_bufLen = 0;
				}
				while (_bufLen < 56) _buf[_bufLen++] = 0;
				for (int i = 7; i >= 0; --i) {
					_buf[56 + (7 - i)] = static_cast<std::uint8_t>((_bitLen >> (i * 8)) & 0xFF);
				}
				Transform(_buf.data());

				std::array<std::uint8_t, 32> out{};
				for (std::size_t i = 0; i < 8; ++i) {
					out[i * 4 + 0] = static_cast<std::uint8_t>((_state[i] >> 24) & 0xFF);
					out[i * 4 + 1] = static_cast<std::uint8_t>((_state[i] >> 16) & 0xFF);
					out[i * 4 + 2] = static_cast<std::uint8_t>((_state[i] >> 8) & 0xFF);
					out[i * 4 + 3] = static_cast<std::uint8_t>(_state[i] & 0xFF);
				}
				return out;
			}

		private:
			static inline std::uint32_t RotR(std::uint32_t x, std::uint32_t n) noexcept
			{
				return (x >> n) | (x << (32 - n));
			}

			void Transform(const std::uint8_t* block) noexcept
			{
				static constexpr std::uint32_t kK[64] = {
					0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
					0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
					0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
					0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
					0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
					0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
					0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
					0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
				};
				std::uint32_t w[64]{};
				for (int i = 0; i < 16; ++i) {
					w[i] = (static_cast<std::uint32_t>(block[i * 4 + 0]) << 24) |
					       (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16) |
					       (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8) |
					       static_cast<std::uint32_t>(block[i * 4 + 3]);
				}
				for (int i = 16; i < 64; ++i) {
					const std::uint32_t s0 = RotR(w[i - 15], 7) ^ RotR(w[i - 15], 18) ^ (w[i - 15] >> 3);
					const std::uint32_t s1 = RotR(w[i - 2], 17) ^ RotR(w[i - 2], 19) ^ (w[i - 2] >> 10);
					w[i] = w[i - 16] + s0 + w[i - 7] + s1;
				}
				std::uint32_t a = _state[0], b = _state[1], c = _state[2], d = _state[3];
				std::uint32_t e = _state[4], f = _state[5], g = _state[6], h = _state[7];
				for (int i = 0; i < 64; ++i) {
					const std::uint32_t S1 = RotR(e, 6) ^ RotR(e, 11) ^ RotR(e, 25);
					const std::uint32_t ch = (e & f) ^ ((~e) & g);
					const std::uint32_t t1 = h + S1 + ch + kK[i] + w[i];
					const std::uint32_t S0 = RotR(a, 2) ^ RotR(a, 13) ^ RotR(a, 22);
					const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
					const std::uint32_t t2 = S0 + maj;
					h = g; g = f; f = e; e = d + t1;
					d = c; c = b; b = a; a = t1 + t2;
				}
				_state[0] += a; _state[1] += b; _state[2] += c; _state[3] += d;
				_state[4] += e; _state[5] += f; _state[6] += g; _state[7] += h;
			}

			std::array<std::uint32_t, 8> _state{
				0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
				0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
			};
			std::array<std::uint8_t, 64> _buf{};
			std::size_t                  _bufLen{ 0 };
			std::uint64_t                _bitLen{ 0 };
		};

		std::string ToLowerHex(const std::uint8_t* a_data, std::size_t a_len)
		{
			static constexpr char kHex[] = "0123456789abcdef";
			std::string           out(a_len * 2, '0');
			for (std::size_t i = 0; i < a_len; ++i) {
				out[i * 2] = kHex[(a_data[i] >> 4) & 0xF];
				out[i * 2 + 1] = kHex[a_data[i] & 0xF];
			}
			return out;
		}

		std::string ToLowerAscii(std::string a_s)
		{
			for (char& c : a_s) {
				if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
			}
			return a_s;
		}

		std::string ComputeFileSha256(const std::wstring& a_path, std::uint64_t& a_outSize)
		{
			a_outSize = 0;
			HANDLE hFile = CreateFileW(a_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
				nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
			if (hFile == INVALID_HANDLE_VALUE) {
				return {};
			}

			LARGE_INTEGER li{};
			if (GetFileSizeEx(hFile, &li) && li.QuadPart >= 0) {
				a_outSize = static_cast<std::uint64_t>(li.QuadPart);
			}

			Sha256                          hasher{};
			std::array<std::uint8_t, 65536> buf{};
			DWORD                           read = 0;
			while (ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &read, nullptr) && read > 0) {
				hasher.Update(buf.data(), read);
			}
			CloseHandle(hFile);
			const auto digest = hasher.Final();
			return ToLowerHex(digest.data(), digest.size());
		}

		std::string WideToUtf8(const std::wstring& a_w)
		{
			if (a_w.empty()) return {};
			int needed = WideCharToMultiByte(CP_UTF8, 0, a_w.data(), static_cast<int>(a_w.size()), nullptr, 0, nullptr, nullptr);
			if (needed <= 0) return {};
			std::string out(static_cast<std::size_t>(needed), '\0');
			WideCharToMultiByte(CP_UTF8, 0, a_w.data(), static_cast<int>(a_w.size()), out.data(), needed, nullptr, nullptr);
			return out;
		}

		FsmpOffsets MakeBuiltinFsmp411Avx512()
		{
			FsmpOffsets o{};
			o.label = "FSMP 4.1.1 (avx512)";
			o.fsmpVersion = "4.1.1.0";
			o.variant = "avx512";
			o.sha256 = "6792c6be05070dbc44d7b24191313b3b83e77da9b246ff5d1d694e76b30ad48e";
			o.source = "builtin";
			o.rvaSkyrimBoneVftable = 0x2D5C00;
			o.rvaRigidBodyVftable = 0x2CBD08;
			return o;
		}

		std::optional<FsmpOffsets> TryParseOffsetJson(const std::filesystem::path& a_path)
		{
			std::ifstream ifs(a_path, std::ios::binary);
			if (!ifs) return std::nullopt;
			std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
			if (text.empty()) return std::nullopt;

			FsmpOffsets o{};
			o.source = "json:" + a_path.filename().string();

			auto extractString = [&](std::string_view a_key) -> std::optional<std::string> {
				std::string needle = "\"";
				needle.append(a_key);
				needle.push_back('"');
				auto pos = text.find(needle);
				if (pos == std::string::npos) return std::nullopt;
				pos = text.find(':', pos + needle.size());
				if (pos == std::string::npos) return std::nullopt;
				++pos;
				while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n')) ++pos;
				if (pos >= text.size() || text[pos] != '"') return std::nullopt;
				auto q2 = text.find('"', pos + 1);
				if (q2 == std::string::npos) return std::nullopt;
				return text.substr(pos + 1, q2 - pos - 1);
			};

			auto extractU32 = [&](std::string_view a_key, std::uint32_t& a_dst) {
				if (auto s = extractString(a_key)) {
					try { a_dst = static_cast<std::uint32_t>(std::stoul(*s, nullptr, 0)); return; } catch (...) {}
				}
				std::string needle = "\"";
				needle.append(a_key);
				needle.push_back('"');
				auto pos = text.find(needle);
				if (pos == std::string::npos) return;
				pos = text.find(':', pos + needle.size());
				if (pos == std::string::npos) return;
				++pos;
				while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\r' || text[pos] == '\n')) ++pos;
				if (pos < text.size() && (text[pos] >= '0' && text[pos] <= '9')) {
					try { a_dst = static_cast<std::uint32_t>(std::stoul(text.c_str() + pos, nullptr, 0)); } catch (...) {}
				}
			};

			auto extractI32 = [&](std::string_view a_key, std::int32_t& a_dst) {
				std::uint32_t tmp = static_cast<std::uint32_t>(a_dst);
				extractU32(a_key, tmp);
				a_dst = static_cast<std::int32_t>(tmp);
			};

			auto sha = extractString("sha256");
			if (!sha || sha->size() != 64) return std::nullopt;
			o.sha256 = ToLowerAscii(*sha);
			if (auto v = extractString("label")) o.label = *v;
			if (auto v = extractString("fsmpVersion")) o.fsmpVersion = *v;
			if (auto v = extractString("variant")) o.variant = *v;
			if (o.label.empty()) o.label = o.fsmpVersion + " (" + o.variant + ")";

			extractI32("expectedIfaceMajor", o.expectedIfaceMajor);
			extractI32("expectedBulletMajor", o.expectedBulletMajor);
			extractI32("expectedBulletMinor", o.expectedBulletMinor);
			extractU32("rvaSkyrimBoneVftable", o.rvaSkyrimBoneVftable);
			extractU32("rvaRigidBodyVftable", o.rvaRigidBodyVftable);
			extractU32("offColFlags", o.offColFlags);
			extractU32("offColActivationState", o.offColActivationState);
			extractU32("offColInternalType", o.offColInternalType);
			extractU32("offColUserObjectPtr", o.offColUserObjectPtr);
			extractU32("offRbLinearDamping", o.offRbLinearDamping);
			extractU32("offRbAngularDamping", o.offRbAngularDamping);
			extractU32("offRbConstraintRefsSize", o.offRbConstraintRefsSize);
			extractU32("offRbConstraintRefsData", o.offRbConstraintRefsData);
			extractU32("offBoneName", o.offBoneName);
			extractU32("offBoneGravityFactor", o.offBoneGravityFactor);
			extractU32("offBoneRigidBody", o.offBoneRigidBody);
			extractU32("offSkyrimBoneNode", o.offSkyrimBoneNode);
			extractU32("offSkyrimBoneSkeleton", o.offSkyrimBoneSkeleton);
			extractU32("offCstObjectType", o.offCstObjectType);
			extractU32("offCstRbA", o.offCstRbA);
			extractU32("offCstRbB", o.offCstRbB);
			extractU32("offLinLowerLimit", o.offLinLowerLimit);
			extractU32("offLinUpperLimit", o.offLinUpperLimit);
			extractU32("offLinEnableSpring", o.offLinEnableSpring);
			extractU32("offLinStiffness", o.offLinStiffness);
			extractU32("offLinDamping", o.offLinDamping);
			extractU32("offLinEquilibrium", o.offLinEquilibrium);
			extractU32("offAngLimitsBase", o.offAngLimitsBase);
			extractU32("offAngLimitsStride", o.offAngLimitsStride);
			extractU32("offAngLoLimit", o.offAngLoLimit);
			extractU32("offAngHiLimit", o.offAngHiLimit);
			extractU32("offAngEnableSpring", o.offAngEnableSpring);
			extractU32("offAngStiffness", o.offAngStiffness);
			extractU32("offAngDamping", o.offAngDamping);
			extractU32("offAngEquilibrium", o.offAngEquilibrium);

			return o;
		}
		std::string TrimAscii(std::string_view a_sv)
		{
			std::size_t b = 0;
			std::size_t e = a_sv.size();
			while (b < e && (a_sv[b] == ' ' || a_sv[b] == '\t' || a_sv[b] == '\r' || a_sv[b] == '\n')) ++b;
			while (e > b && (a_sv[e - 1] == ' ' || a_sv[e - 1] == '\t' || a_sv[e - 1] == '\r' || a_sv[e - 1] == '\n')) --e;
			return std::string(a_sv.substr(b, e - b));
		}

		bool ParseBoolString(std::string_view a_val, bool a_default)
		{
			const auto low = ToLowerAscii(TrimAscii(a_val));
			if (low == "1" || low == "true" || low == "yes" || low == "on") return true;
			if (low == "0" || low == "false" || low == "no" || low == "off") return false;
			return a_default;
		}

		std::string QueryFileVersionString(const std::wstring& a_path)
		{
			DWORD dummy = 0;
			const DWORD sz = GetFileVersionInfoSizeW(a_path.c_str(), &dummy);
			if (sz == 0) return {};
			std::vector<std::uint8_t> buf(sz);
			if (!GetFileVersionInfoW(a_path.c_str(), 0, sz, buf.data())) return {};
			VS_FIXEDFILEINFO* ffi = nullptr;
			UINT              ffiLen = 0;
			if (!VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void**>(&ffi), &ffiLen) || !ffi || ffiLen < sizeof(VS_FIXEDFILEINFO)) {
				return {};
			}
			char out[64]{};
			std::snprintf(out, sizeof(out), "%u.%u.%u.%u",
				static_cast<unsigned>(HIWORD(ffi->dwFileVersionMS)),
				static_cast<unsigned>(LOWORD(ffi->dwFileVersionMS)),
				static_cast<unsigned>(HIWORD(ffi->dwFileVersionLS)),
				static_cast<unsigned>(LOWORD(ffi->dwFileVersionLS)));
			return std::string(out);
		}

		std::string DecodeSksePackedVersion(std::uint32_t a_pv)
		{
			const unsigned major = (a_pv >> 24) & 0xFFu;
			const unsigned minor = (a_pv >> 16) & 0xFFu;
			const unsigned patch = (a_pv >> 4) & 0xFFFu;
			const unsigned sub = a_pv & 0xFu;
			char           buf[48]{};
			std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", major, minor, patch, sub);
			return std::string(buf);
		}

		void ReadPeDiagnostics(std::uintptr_t a_base, HMODULE a_mod, ModuleIdentity& a_out)
		{
			IMAGE_DOS_HEADER dos{};
			if (!SafeReadMemory(a_base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x10000) {
				return;
			}
			std::uint32_t sig = 0;
			IMAGE_FILE_HEADER fh{};
			IMAGE_OPTIONAL_HEADER64 oh{};
			const auto ntBase = a_base + static_cast<std::uintptr_t>(dos.e_lfanew);
			if (!SafeReadMemory(ntBase, &sig, sizeof(sig)) || sig != IMAGE_NT_SIGNATURE) return;
			if (!SafeReadMemory(ntBase + 4, &fh, sizeof(fh))) return;
			if (fh.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER64)) return;
			if (!SafeReadMemory(ntBase + 4 + sizeof(IMAGE_FILE_HEADER), &oh, sizeof(oh))) return;
			if (oh.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;

			a_out.sizeOfImage = oh.SizeOfImage;

			// Read CodeView RSDS PDB basename + GUID:age (never logs full local build path)
			const auto& dbgDir = oh.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
			if (dbgDir.VirtualAddress != 0 && dbgDir.Size >= sizeof(IMAGE_DEBUG_DIRECTORY) &&
				dbgDir.VirtualAddress + dbgDir.Size <= oh.SizeOfImage) {
				const std::size_t count = dbgDir.Size / sizeof(IMAGE_DEBUG_DIRECTORY);
				for (std::size_t i = 0; i < count && i < 16; ++i) {
					IMAGE_DEBUG_DIRECTORY entry{};
					if (!SafeReadMemory(a_base + dbgDir.VirtualAddress + i * sizeof(entry), &entry, sizeof(entry))) break;
					if (entry.Type != IMAGE_DEBUG_TYPE_CODEVIEW || entry.AddressOfRawData == 0 || entry.SizeOfData < 25) continue;
					if (entry.AddressOfRawData + entry.SizeOfData > oh.SizeOfImage) continue;
					struct CvRsdsHeader
					{
						std::uint32_t signature;
						std::uint32_t d1;
						std::uint16_t d2;
						std::uint16_t d3;
						std::uint8_t  d4[8];
						std::uint32_t age;
					};
					CvRsdsHeader hdr{};
					if (!SafeReadMemory(a_base + entry.AddressOfRawData, &hdr, sizeof(hdr))) continue;
					if (hdr.signature != 0x53445352u) continue;  // 'RSDS'
					char guidBuf[80]{};
					std::snprintf(guidBuf, sizeof(guidBuf),
						"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X:%u",
						hdr.d1, hdr.d2, hdr.d3,
						hdr.d4[0], hdr.d4[1], hdr.d4[2], hdr.d4[3],
						hdr.d4[4], hdr.d4[5], hdr.d4[6], hdr.d4[7],
						hdr.age);
					a_out.pdbGuidAge = guidBuf;

					const std::size_t pathCap = std::min<std::size_t>(entry.SizeOfData - 24, 512);
					std::string       rawPath(pathCap, '\0');
					if (SafeReadMemory(a_base + entry.AddressOfRawData + 24, rawPath.data(), pathCap)) {
						const auto nul = rawPath.find('\0');
						if (nul != std::string::npos) rawPath.resize(nul);
						const auto slash = rawPath.find_last_of("\\/");
						a_out.pdbName = (slash == std::string::npos) ? rawPath : rawPath.substr(slash + 1);
					}
					break;
				}
			}

			// Read exported SKSEPlugin_Version if present
			if (auto* verSym = reinterpret_cast<const void*>(GetProcAddress(a_mod, "SKSEPlugin_Version"))) {
				struct SkseVerPrefix
				{
					std::uint32_t dataVersion;
					std::uint32_t pluginVersion;
					char          name[256];
				};
				SkseVerPrefix vp{};
				if (SafeReadMemory(reinterpret_cast<std::uintptr_t>(verSym), &vp, sizeof(vp))) {
					a_out.sksePluginVersion = DecodeSksePackedVersion(vp.pluginVersion);
					const std::size_t nlen = ::strnlen(vp.name, sizeof(vp.name));
					a_out.sksePluginName.assign(vp.name, nlen);
				}
			}
		}

		struct SectionCopy
		{
			std::uint32_t             vrva{ 0 };
			std::vector<std::uint8_t> data;
		};

		std::uint32_t ReadU32LE(const std::vector<std::uint8_t>& a_b, std::size_t a_off) noexcept
		{
			std::uint32_t v = 0;
			std::memcpy(&v, a_b.data() + a_off, sizeof(v));
			return v;
		}

		std::uint64_t ReadU64LE(const std::vector<std::uint8_t>& a_b, std::size_t a_off) noexcept
		{
			std::uint64_t v = 0;
			std::memcpy(&v, a_b.data() + a_off, sizeof(v));
			return v;
		}

		std::vector<std::uint32_t> FindTypeDescriptorRvas(
			const std::vector<SectionCopy>& a_secs,
			std::string_view                a_mangledName)
		{
			std::vector<std::uint32_t> out;
			if (a_mangledName.empty()) return out;
			std::string needle(a_mangledName);
			needle.push_back('\0');
			for (const auto& sec : a_secs) {
				if (sec.data.size() < 16 + needle.size()) continue;
				const char* base = reinterpret_cast<const char*>(sec.data.data());
				const std::size_t limit = sec.data.size() - needle.size();
				std::size_t pos = 16;
				while (pos <= limit) {
					const auto* hit = static_cast<const char*>(std::memchr(base + pos, needle[0], limit - pos + 1));
					if (!hit) break;
					const auto idx = static_cast<std::size_t>(hit - base);
					if (std::memcmp(base + idx, needle.data(), needle.size()) == 0) {
						const auto pVft = ReadU64LE(sec.data, idx - 16);
						if (pVft >= 0x10000ULL && (pVft & 0x7ULL) == 0ULL) {
							out.push_back(sec.vrva + static_cast<std::uint32_t>(idx - 16));
						}
					}
					pos = idx + 1;
				}
			}
			return out;
		}

		std::vector<std::uint32_t> FindRttiVftables(
			const std::vector<SectionCopy>& a_secs,
			std::uintptr_t                  a_baseAddress,
			std::uint32_t                   a_sizeOfImage,
			std::string_view                a_mangledName,
			bool                            a_requireZeroOffset,
			bool                            a_requirePositiveOffset,
			bool&                           a_outHasTd)
		{
			const auto tds = FindTypeDescriptorRvas(a_secs, a_mangledName);
			a_outHasTd = !tds.empty();
			std::vector<std::uint32_t> cols;
			for (auto tdRva : tds) {
				for (const auto& sec : a_secs) {
					if (sec.data.size() < 24) continue;
					for (std::size_t i = 0; i + 24 <= sec.data.size(); i += 4) {
						if (ReadU32LE(sec.data, i) != 1u) continue;        // signature (x64 COL_SIG_REV1)
						if (ReadU32LE(sec.data, i + 12) != tdRva) continue; // pTypeDescriptor
						if (ReadU32LE(sec.data, i + 8) != 0u) continue;    // cdOffset
						const auto off = ReadU32LE(sec.data, i + 4);
						if (a_requireZeroOffset && off != 0u) continue;
						if (a_requirePositiveOffset && off == 0u) continue;
						const auto pChd = ReadU32LE(sec.data, i + 16);
						const auto pSelf = ReadU32LE(sec.data, i + 20);
						const auto colRva = sec.vrva + static_cast<std::uint32_t>(i);
						if (pSelf == colRva && pChd > 0u && pChd < a_sizeOfImage) {
							cols.push_back(colRva);
						}
					}
				}
			}

			std::vector<std::uint32_t> vfts;
			const auto                 imgEnd = a_baseAddress + a_sizeOfImage;
			for (auto colRva : cols) {
				const std::uint64_t meta = static_cast<std::uint64_t>(a_baseAddress + colRva);
				for (const auto& sec : a_secs) {
					if (sec.data.size() < 16) continue;
					for (std::size_t i = 0; i + 16 <= sec.data.size(); i += 8) {
						if (ReadU64LE(sec.data, i) != meta) continue;
						const auto slot0 = ReadU64LE(sec.data, i + 8);
						if (slot0 < a_baseAddress || slot0 >= imgEnd) continue;
						const auto vftRva = sec.vrva + static_cast<std::uint32_t>(i + 8);
						if (std::find(vfts.begin(), vfts.end(), vftRva) == vfts.end()) {
							vfts.push_back(vftRva);
						}
					}
				}
			}
			return vfts;
		}
	}

	bool SafeReadMemory(std::uintptr_t a_addr, void* a_dst, std::size_t a_len) noexcept
	{
		if (a_addr < 0x10000ULL || !a_dst || a_len == 0) return false;
		if (a_addr >= 0x0000800000000000ULL) return false;
		__try {
			std::memcpy(a_dst, reinterpret_cast<const void*>(a_addr), a_len);
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool SafeReadAsciiString(std::uintptr_t a_addr, char* a_dst, std::size_t a_cap, std::size_t& a_outLen) noexcept
	{
		a_outLen = 0;
		if (a_addr < 0x10000ULL || !a_dst || a_cap < 2) return false;
		if (a_addr >= 0x0000800000000000ULL) return false;
		__try {
			const auto* p = reinterpret_cast<const char*>(a_addr);
			for (std::size_t i = 0; i + 1 < a_cap; ++i) {
				const unsigned char c = static_cast<unsigned char>(p[i]);
				if (c == 0) {
					a_dst[i] = '\0';
					a_outLen = i;
					return true;
				}
				if (c < 0x20u || c > 0x7Eu) {
					a_dst[0] = '\0';
					return false;
				}
				a_dst[i] = static_cast<char>(c);
			}
			a_dst[a_cap - 1] = '\0';
			a_outLen = a_cap - 1;
			return true;
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			a_dst[0] = '\0';
			a_outLen = 0;
			return false;
		}
	}

	RuntimeConfig LoadRuntimeConfig(const char* a_iniPath)
	{
		RuntimeConfig cfg{};
		if (!a_iniPath || a_iniPath[0] == '\0') return cfg;
		std::ifstream ifs(a_iniPath);
		if (!ifs) return cfg;
		cfg.loadedFromFile = true;

		std::string section;
		std::string line;
		while (std::getline(ifs, line)) {
			// Strip inline comments
			const auto sc = line.find_first_of(";#");
			if (sc != std::string::npos) line.resize(sc);
			auto trimmed = TrimAscii(line);
			if (trimmed.empty()) continue;
			if (trimmed.front() == '[' && trimmed.back() == ']' && trimmed.size() >= 2) {
				section = ToLowerAscii(TrimAscii(std::string_view(trimmed).substr(1, trimmed.size() - 2)));
				continue;
			}
			if (!section.empty() && section != "general" && section != "fallback") continue;
			const auto eq = trimmed.find('=');
			if (eq == std::string::npos) continue;
			const auto key = ToLowerAscii(TrimAscii(std::string_view(trimmed).substr(0, eq)));
			const auto val = TrimAscii(std::string_view(trimmed).substr(eq + 1));
			if (key == "ballowverifiedfallback") {
				cfg.allowVerifiedFallback = ParseBoolString(val, cfg.allowVerifiedFallback);
			} else if (key == "iminfallbackbones") {
				try { cfg.minFallbackBones = std::clamp<std::int32_t>(std::stoi(val), 1, 100); } catch (...) {}
			} else if (key == "iminfallbackconstraints") {
				try { cfg.minFallbackConstraints = std::clamp<std::int32_t>(std::stoi(val), 0, 100); } catch (...) {}
			}
		}
		return cfg;
	}

	ModuleIdentity InspectFsmpModule(std::uintptr_t a_hintAddress)
	{
		ModuleIdentity id{};
		HMODULE        hMod = nullptr;
		if (a_hintAddress >= 0x10000ULL && a_hintAddress < 0x0000800000000000ULL) {
			if (GetModuleHandleExA(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast<LPCSTR>(a_hintAddress),
					&hMod) && hMod) {
				id.resolvedFromInterface = true;
			}
		}
		if (!hMod) {
			hMod = GetModuleHandleA("hdtsmp64.dll");
		}
		if (!hMod) return id;

		id.loaded = true;
		id.baseAddress = reinterpret_cast<std::uintptr_t>(hMod);

		std::wstring wpath(MAX_PATH * 4, L'\0');
		DWORD        len = GetModuleFileNameW(hMod, wpath.data(), static_cast<DWORD>(wpath.size()));
		if (len > 0 && len < wpath.size()) {
			wpath.resize(len);
			id.filePathUtf8 = WideToUtf8(wpath);
			const auto slash = id.filePathUtf8.find_last_of("\\/");
			id.moduleNameUtf8 = (slash == std::string::npos) ? id.filePathUtf8 : id.filePathUtf8.substr(slash + 1);
			id.sha256Lower = ComputeFileSha256(wpath, id.fileSize);
			id.fileVersion = QueryFileVersionString(wpath);
		}
		ReadPeDiagnostics(id.baseAddress, hMod, id);
		return id;
	}

	std::optional<FsmpOffsets> ResolveOffsetsForSha256(const std::string& a_sha256Lower, const char* a_offsetsDir)
	{
		if (a_sha256Lower.size() != 64) return std::nullopt;

		std::error_code       ec;
		std::filesystem::path dir(a_offsetsDir ? a_offsetsDir : "");
		if (!dir.empty() && std::filesystem::is_directory(dir, ec)) {
			for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
				if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;
				if (auto parsed = TryParseOffsetJson(entry.path())) {
					if (parsed->sha256 == a_sha256Lower) {
						return parsed;
					}
				}
			}
		}

		auto builtin = MakeBuiltinFsmp411Avx512();
		if (builtin.sha256 == a_sha256Lower) {
			return builtin;
		}
		return std::nullopt;
	}

	RttiProbeResult ScanFsmpRttiVftables(std::uintptr_t a_baseAddress, std::uint32_t a_sizeOfImage)
	{
		RttiProbeResult res{};
		res.scanned = true;
		if (a_baseAddress < 0x10000ULL || a_sizeOfImage < 0x1000u) return res;

		IMAGE_DOS_HEADER dos{};
		if (!SafeReadMemory(a_baseAddress, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0x10000) {
			return res;
		}
		IMAGE_FILE_HEADER fh{};
		const auto        ntBase = a_baseAddress + static_cast<std::uintptr_t>(dos.e_lfanew);
		if (!SafeReadMemory(ntBase + 4, &fh, sizeof(fh))) return res;

		const auto secTable = ntBase + 4 + sizeof(IMAGE_FILE_HEADER) + fh.SizeOfOptionalHeader;
		std::vector<SectionCopy> secs;
		for (std::uint16_t i = 0; i < fh.NumberOfSections && i < 64; ++i) {
			IMAGE_SECTION_HEADER sh{};
			if (!SafeReadMemory(secTable + i * sizeof(sh), &sh, sizeof(sh))) break;
			if (!(sh.Characteristics & IMAGE_SCN_MEM_READ)) continue;
			if (sh.Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_DISCARDABLE)) continue;
			const std::uint32_t vsz = sh.Misc.VirtualSize ? sh.Misc.VirtualSize : sh.SizeOfRawData;
			if (vsz == 0 || sh.VirtualAddress == 0 || sh.VirtualAddress + vsz > a_sizeOfImage) continue;
			if (vsz > 64u * 1024u * 1024u) continue;
			// Skip .rsrc and .reloc for speed
			char sname[9]{};
			std::memcpy(sname, sh.Name, 8);
			if (std::strcmp(sname, ".rsrc") == 0 || std::strcmp(sname, ".reloc") == 0) continue;

			SectionCopy copy{};
			copy.vrva = sh.VirtualAddress;
			copy.data.resize(vsz);
			bool ok = true;
			constexpr std::size_t kChunk = 65536;
			for (std::size_t off = 0; off < vsz; off += kChunk) {
				const std::size_t n = std::min<std::size_t>(kChunk, vsz - off);
				if (!SafeReadMemory(a_baseAddress + sh.VirtualAddress + off, copy.data.data() + off, n)) {
					ok = false;
					break;
				}
			}
			if (ok) secs.push_back(std::move(copy));
		}

		const auto boneVfts = FindRttiVftables(secs, a_baseAddress, a_sizeOfImage, ".?AVSkyrimBone@hdt@@", true, false, res.hasSkyrimBoneTd);
		res.skyrimBoneMatchCount = static_cast<std::uint32_t>(boneVfts.size());
		if (boneVfts.size() == 1) res.rvaSkyrimBoneVftable = boneVfts[0];

		const auto rbVfts = FindRttiVftables(secs, a_baseAddress, a_sizeOfImage, ".?AVbtRigidBody@@", true, false, res.hasRigidBodyTd);
		res.rigidBodyMatchCount = static_cast<std::uint32_t>(rbVfts.size());
		if (rbVfts.size() == 1) res.rvaRigidBodyVftable = rbVfts[0];

		bool hasG6Td = false;
		const auto g6Vfts = FindRttiVftables(secs, a_baseAddress, a_sizeOfImage, ".?AVGeneric6DofConstraint@hdt@@", false, true, hasG6Td);
		for (auto r : g6Vfts) res.rvaD6Spring2Vftables.push_back(r);

		bool hasRawD6Td = false;
		const auto rawD6Vfts = FindRttiVftables(secs, a_baseAddress, a_sizeOfImage, ".?AVbtGeneric6DofSpring2Constraint@@", true, false, hasRawD6Td);
		for (auto r : rawD6Vfts) {
			if (std::find(res.rvaD6Spring2Vftables.begin(), res.rvaD6Spring2Vftables.end(), r) == res.rvaD6Spring2Vftables.end()) {
				res.rvaD6Spring2Vftables.push_back(r);
			}
		}
		res.hasD6Spring2Td = hasG6Td || hasRawD6Td;
		res.hasPluginIfaceTd = !FindTypeDescriptorRvas(secs, ".?AVPluginInterfaceImpl@hdt@@").empty();
		return res;
	}

	FsmpOffsets MakeFsmp411FallbackTemplate(
		const RttiProbeResult& a_rtti,
		std::int32_t           a_ifaceMajor,
		std::int32_t           a_bulletMajor,
		std::int32_t           a_bulletMinor)
	{
		FsmpOffsets o{};
		o.label = "FSMP 4.1.1-compat (RTTI fallback)";
		o.fsmpVersion = "4.1.1-compat";
		o.variant = "rtti-fallback";
		o.source = "rtti-fallback-pending";
		o.expectedIfaceMajor = a_ifaceMajor;
		o.expectedBulletMajor = a_bulletMajor;
		o.expectedBulletMinor = a_bulletMinor;
		o.rvaSkyrimBoneVftable = a_rtti.rvaSkyrimBoneVftable;
		o.rvaRigidBodyVftable = a_rtti.rvaRigidBodyVftable;
		return o;
	}

	std::string FormatRttiSummary(const RttiProbeResult& a_rtti)
	{
		if (!a_rtti.scanned) return "not-scanned";
		char buf[256]{};
		std::snprintf(buf, sizeof(buf),
			"td=%d/4 boneVt=%u(0x%X) rbVt=%u(0x%X) d6s2Vt=%zu(0x%X)",
			(a_rtti.hasSkyrimBoneTd ? 1 : 0) + (a_rtti.hasRigidBodyTd ? 1 : 0) +
				(a_rtti.hasD6Spring2Td ? 1 : 0) + (a_rtti.hasPluginIfaceTd ? 1 : 0),
			a_rtti.skyrimBoneMatchCount, a_rtti.rvaSkyrimBoneVftable,
			a_rtti.rigidBodyMatchCount, a_rtti.rvaRigidBodyVftable,
			a_rtti.rvaD6Spring2Vftables.size(),
			a_rtti.rvaD6Spring2Vftables.empty() ? 0u : a_rtti.rvaD6Spring2Vftables[0]);
		return std::string(buf);
	}
}
