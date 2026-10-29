/*  Havok Format Library
    Copyright(C) 2016-2020 Lukas Cone

    This program is free software : you can redistribute it and / or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.If not, see <https://www.gnu.org/licenses/>.
*/

#include "format_new.hpp"
#include "datas/binreader.hpp"
#include "datas/binwritter.hpp"
#include "datas/except.hpp"
#include "datas/master_printer.hpp"
#include "internal/hk_internal_api.hpp"
#include <algorithm>
#include <limits>
#include <map>
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>

template <class C> void PtrGuard(const C *val) {
  if (!val) {
    throw std::runtime_error("nullptr detected");
  }
}

template <uint32 tag> struct Read {
  static auto e(BinReaderRef, hkChunk *, hkxNewHeader *){};
};

template <> struct Read<1> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *) {
    PtrGuard(holder);

    rd.Skip(holder->Size());
  };
};

template <> struct Read<CompileFourCC("SDKV")> {
  static auto e(BinReaderRef rd, hkChunk *, hkxNewHeader *root) {
    PtrGuard(root);
    char buff[8];

    rd.Read(buff);
    buff[4] = 0;

    uint32 version = atoi(buff);

    auto convert = [&] {
      switch (version) {
      case 2015:
        return HK2015;
      case 2016:
        return HK2016;
      case 2017:
        return HK2017;
	  case 2018:
		return HK2018;
	  case 2019:
		return HK2019;
      default:
        return HKUNKVER;
      }
    };

    root->toolset = convert();

    if (root->toolset == HKUNKVER) {
      throw es::InvalidVersionError(version);
    }
  };
};

template <> struct Read<CompileFourCC("DATA")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    PtrGuard(holder);
    PtrGuard(root);

    const uint32 dataSize = holder->Size();
    rd.ReadContainer(root->dataBuffer, dataSize);
  };
};

void ReadTypeNames(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root,
                   std::string &outBuffer, hkxNewHeader::StrVec &outVec) {
  PtrGuard(holder);
  PtrGuard(root);

  const uint32 bufferSize = holder->Size();
  rd.ReadContainer(outBuffer, bufferSize);
  char *buffer = &outBuffer[0];
  es::string_view lastName = buffer;

  for (uint32 t = 0; t < bufferSize; t++) {
    if (!buffer[t]) {
      outVec.push_back(lastName);
      lastName = buffer + t + 1;

      if (lastName.empty()) {
        break;
      }
    }
  }
}

HWND GetMaxMainWindow() {
  // 2 attempts at getting max's window handle, 3rd is a fallback
  HWND hwnd = FindWindowA("3DSMAX", NULL);
  if (hwnd) return hwnd;
  hwnd = FindWindowA(NULL, "Autodesk 3ds Max");
  if (hwnd) return hwnd;
  return GetForegroundWindow();
}

std::string OpenFileDialog(const std::string& initialDir) {
	char filename[MAX_PATH] = "";

	OPENFILENAMEA ofn;
	ZeroMemory(&ofn, sizeof(ofn));
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = GetMaxMainWindow();
	ofn.lpstrFile = filename;
	ofn.nMaxFile = MAX_PATH;
	ofn.lpstrFilter = "Compendium Files (*.compendium)\0*.compendium\0All Files (*.*)\0*.*\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrInitialDir = initialDir.c_str();
	ofn.lpstrTitle = "Select Havok Compendium File";
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

	if (GetOpenFileNameA(&ofn)) {
		return std::string(filename);
	}

	return ""; // User cancelled
}

std::string FindCompendiumWindows(const std::string& sourceFilePath) {
	// Extract directory from source file path
	size_t lastSlash = sourceFilePath.find_last_of("\\/");
	std::string directory = sourceFilePath.substr(0, lastSlash + 1);
	std::string searchPattern = directory + "*.compendium";

	WIN32_FIND_DATAA findData;
	HANDLE hFind = FindFirstFileA(searchPattern.c_str(), &findData);

	if (hFind != INVALID_HANDLE_VALUE) {
		std::string result = directory + findData.cFileName;
		FindClose(hFind);
		return result;
	}

	FindClose(hFind);
	printwarning("[Havok] No compendium file found in " << directory);
	printline("[Havok] Select compendium file manually...");

	std::string selectedPath = OpenFileDialog(directory);
	if (!selectedPath.empty()) {
		return selectedPath;
	}
	throw std::runtime_error("No compendium file found");
}

template <> struct Read<CompileFourCC("TCRF")> {
	static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
		PtrGuard(holder);
		PtrGuard(root);

		const size_t savepos = rd.Tell();

		uint64 hash;
		rd.Read(hash);
		root->tcmHash = hash;

		const int32 diff = static_cast<int32>(holder->Size()) -
			static_cast<int32>(rd.Tell() - savepos);
		rd.Skip(diff);

		try {
			std::string compendiumPath = FindCompendiumWindows(root->sourceFilePath);

			BinReader tcmReader(compendiumPath);

			hkChunk tcmHeader;
			tcmReader.Read(tcmHeader);
			tcmHeader.Reorder();

			if (tcmHeader.tag != CompileFourCC("TCM0")) {
				throw es::InvalidHeaderError(tcmHeader.tag);
			}

			const uint32 compendiumSize = tcmHeader.Size();
			const size_t endPos = tcmReader.Tell() + compendiumSize - 8;

			// Process compendium chunks, populating the tagfile root header
			while (tcmReader.Tell() < endPos) {
				hkChunk compChunk;
				compChunk.Read(tcmReader, root); // Pass the SAME root!
			}

		}
		catch (const std::exception& e) {
			printwarning("[Havok] Failed to load compendium: " << e.what());
		}
	};
};

template <> struct Read<CompileFourCC("TCID")> {
	static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
		PtrGuard(holder);
		PtrGuard(root);

		const size_t savepos = rd.Tell();

		std::vector<uint64> tcmHashes;

		const uint32 numHashes = holder->Size() / sizeof(uint64);

		rd.ReadContainer(tcmHashes, numHashes);

		bool foundMatch = false;
		for (const auto& hash : tcmHashes) {
			if (hash == root->tcmHash) {
				foundMatch = true;
				break;
			}
		}

		if (!foundMatch) {
			throw es::InvalidHeaderError(holder->tag);
		}

		const int32 diff = static_cast<int32>(holder->Size()) -
			static_cast<int32>(rd.Tell() - savepos);
		rd.Skip(diff);
	}
};

template <> struct Read<CompileFourCC("TSTR")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    ReadTypeNames(rd, holder, root, root->classNamesBuffer, root->classNames);
  };
};

template <> struct Read<CompileFourCC("TST1")> : Read<CompileFourCC("TSTR")> {};

template <> struct Read<CompileFourCC("FSTR")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    ReadTypeNames(rd, holder, root, root->memberNamesBuffer, root->memberNames);
  };
};

template <> struct Read<CompileFourCC("FST1")> : Read<CompileFourCC("FSTR")> {};

namespace {
// Variable Length Encoding used by the type sections (TNAM/TNA1, TBDY/TBOD).
// Big endian, no bias, the first byte tells the length:
//   0xxxxxxx          1 byte,   7 bit value
//   10xxxxxx +1       2 bytes, 14 bit value
//   110xxxxx +2       3 bytes, 21 bit value
//   1110xxxx +4       5 bytes, 32 bit value, low 3 bits of the first byte
//                     are bits 32-34
struct VLEReader {
  const uint8 *cur;
  const uint8 *end;
  bool ok = true;

  VLEReader(const uint8 *begin, const uint8 *end_) : cur(begin), end(end_) {}

  size_t Remaining() const { return static_cast<size_t>(end - cur); }

  uint64 Read() {
    if (cur >= end) {
      ok = false;
      return 0;
    }

    const uint8 first = *cur;
    size_t extra;
    uint8 mask;

    if (first < 0x80) {
      extra = 0;
      mask = 0x7F;
    } else if (first < 0xC0) {
      extra = 1;
      mask = 0x3F;
    } else if (first < 0xE0) {
      extra = 2;
      mask = 0x1F;
    } else if (first < 0xF0) {
      extra = 4;
      mask = 0x07;
    } else {
      ok = false;
      return 0;
    }

    if (Remaining() < extra + 1) {
      ok = false;
      return 0;
    }

    uint64 value = first & mask;

    for (size_t i = 1; i <= extra; i++) {
      value = (value << 8) | cur[i];
    }

    cur += extra + 1;
    return value;
  }

  template <class T> T ReadAs() {
    const uint64 value = Read();

    if (value > static_cast<uint64>(std::numeric_limits<T>::max())) {
      ok = false;
    }

    return static_cast<T>(value);
  }
};
} // namespace

// TNAM/TNA1: one entry per type, in type id order (id 1 is the first entry):
//   class name id, template argument count,
//   then per argument: argument name id, value
static void ParseTypeNames(const uint8 *data, size_t size,
                           hkxNewHeader *root) {
  VLEReader vr(data, data + size);
  const uint64 numTypes = vr.Read(); // counts the null type

  if (!vr.ok || !numTypes) {
    throw std::runtime_error("Invalid type count in type name table.");
  }

  const uint64 numClasses = numTypes - 1;

  // every class takes at least 2 bytes
  if (numClasses > vr.Remaining() / 2) {
    throw std::runtime_error("Type count exceeds type name table size.");
  }

  // Template arguments point into this array, so it must not grow afterwards.
  root->weldedClassNames.assign(static_cast<size_t>(numClasses), ClassName());
  const size_t numNames = root->classNames.size();

  for (size_t i = 0; i < numClasses; i++) {
    const std::string classId = "Type #" + std::to_string(i + 1);
    ClassName &cls = root->weldedClassNames[i];
    const uint64 nameId = vr.Read();
    const uint64 numArgs = vr.Read();

    if (!vr.ok) {
      throw std::runtime_error(classId + ": truncated type name table.");
    }

    if (nameId >= numNames) {
      throw std::runtime_error(classId + ": invalid class name id " +
                               std::to_string(nameId));
    }

    // every argument takes at least 2 bytes
    if (numArgs > vr.Remaining() / 2) {
      throw std::runtime_error(classId + ": too many template arguments.");
    }

    cls.className = root->classNames[static_cast<size_t>(nameId)];
    cls.templateArguments.resize(static_cast<size_t>(numArgs));

    for (auto &arg : cls.templateArguments) {
      const uint64 argNameId = vr.Read();
      const uint64 argValue = vr.Read();

      if (!vr.ok) {
        throw std::runtime_error(classId + ": truncated template argument.");
      }

      if (argNameId >= numNames) {
        throw std::runtime_error(classId + ": invalid argument name id " +
                                 std::to_string(argNameId));
      }

      arg.argName = root->classNames[static_cast<size_t>(argNameId)];
      const char kind = arg.argName.size() ? arg.argName.data()[0] : 0;

      if (kind == 't') {
        if (!argValue || argValue > numClasses) {
          throw std::runtime_error(classId + ": invalid argument type id " +
                                   std::to_string(argValue));
        }

        arg.argType = &root->weldedClassNames[static_cast<size_t>(argValue - 1)];
      } else if (kind == 'v') {
        arg.isValue = true;
        arg.argValue = static_cast<int64>(argValue);
      } else {
        throw std::runtime_error(classId +
                                 ": template argument name is neither a type "
                                 "('t') nor a value ('v').");
      }
    }
  }

  for (; vr.cur < vr.end; vr.cur++) {
    if (*vr.cur) {
      printwarning("[Havok] Non-zero byte in type name table padding.");
      break;
    }
  }
}

template <> struct Read<CompileFourCC("TNAM")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    PtrGuard(holder);
    PtrGuard(root);

    std::string buffer;
    rd.ReadContainer(buffer, holder->Size());
    ParseTypeNames(reinterpret_cast<const uint8 *>(buffer.data()),
                   buffer.size(), root);
  };
};

template <> struct Read<CompileFourCC("TNA1")> : Read<CompileFourCC("TNAM")> {}; 

// Type bodies read as: typeId, parentTypeId, opt
static void ReadTypeBody(VLEReader &vr, hkxNewHeader *root) {
  const uint32 typeId = vr.ReadAs<uint32>();
  const uint32 parentId = vr.ReadAs<uint32>();
  const uint32 opt = vr.ReadAs<uint32>();

  if (!vr.ok) {
    throw std::runtime_error("Truncated type body header.");
  }

  const size_t numTypes = root->typeBodies.size();

  if (!typeId || typeId >= numTypes) {
    throw std::runtime_error("Type body has invalid type id " +
                             std::to_string(typeId));
  }

  if (parentId >= numTypes) {
    throw std::runtime_error("Type " + std::to_string(typeId) +
                             " has invalid parent id " +
                             std::to_string(parentId));
  }

  if (opt & ~0xFFu) {
    throw std::runtime_error("Type " + std::to_string(typeId) +
                             " has unknown optional bits.");
  }

  TypeBody &body = root->typeBodies[typeId];

  if (body.present) {
    throw std::runtime_error("Type " + std::to_string(typeId) +
                             " read twice.");
  }

  body.parent = parentId;

  if (opt & 0x01) {
    body.format = vr.ReadAs<uint32>();
  }

  if (opt & 0x02) {
    // Can point past the type count (types without identity), so unchecked.
    body.subtype = vr.ReadAs<uint32>();
  }

  if (opt & 0x04) {
    body.version = static_cast<uint32>(vr.Read());
  }

  if (opt & 0x08) {
    body.size = vr.ReadAs<uint32>();
    body.align = vr.ReadAs<uint32>() & 0xfff; // upper bits: required align
  }

  if (opt & 0x10) {
    body.flags = vr.ReadAs<uint16>();
  }

  if (opt & 0x20) {
    // low 16 bits: data members, high 16 bits: property placeholders
    const uint32 encoded = vr.ReadAs<uint32>();
    const uint32 numFields = encoded & 0xffff;

    // every member takes at least 4 bytes
    if (!vr.ok || numFields > vr.Remaining() / 4) {
      throw std::runtime_error("Type " + std::to_string(typeId) +
                               " has too many members.");
    }

    body.fields.reserve(numFields);

    for (uint32 i = 0; i < numFields; i++) {
      TypeField field;
      const uint16 nameId = vr.ReadAs<uint16>();
      field.flags = vr.ReadAs<uint16>();
      field.offset = vr.ReadAs<uint16>();
      field.typeId = vr.ReadAs<uint32>();

      if (!vr.ok) {
        throw std::runtime_error("Truncated member in type " +
                                 std::to_string(typeId));
      }

      if (nameId >= root->memberNames.size()) {
        throw std::runtime_error("Invalid member name id in type " +
                                 std::to_string(typeId));
      }

      if (!field.typeId || field.typeId >= numTypes) {
        throw std::runtime_error("Invalid member type id in type " +
                                 std::to_string(typeId));
      }

      field.name = root->memberNames[nameId];
      body.fields.push_back(field);
    }
  }

  if (opt & 0x40) {
    const uint32 numInterfaces = vr.ReadAs<uint32>();

    if (!vr.ok || numInterfaces > vr.Remaining() / 2) {
      throw std::runtime_error("Type " + std::to_string(typeId) +
                               " has too many interfaces.");
    }

    for (uint32 i = 0; i < numInterfaces; i++) {
      vr.Read(); // interface type id
      vr.Read(); // offset
    }
  }

  if (opt & 0x80) {
    vr.Read(); // attribute string id, not used
  }

  if (!vr.ok) {
    throw std::runtime_error("Truncated type body " + std::to_string(typeId));
  }

  body.present = true;
}

static void ParseTypeBodies(const uint8 *data, size_t size,
	hkxNewHeader *root) {
	if (root->weldedClassNames.empty()) {
		throw std::runtime_error("Type bodies found before type names.");
	}

	const size_t numTypes = root->weldedClassNames.size() + 1; // + null type

	if (root->typeBodies.size() < numTypes) {
		root->typeBodies.resize(numTypes);
	}

	VLEReader vr(data, data + size);

	while (vr.Remaining() && *vr.cur) {
		ReadTypeBody(vr, root);
	}

	if (vr.Remaining() >= 4) {
		throw std::runtime_error("Type body section has oversized padding.");
	}

	for (; vr.cur < vr.end; vr.cur++) {
		if (*vr.cur) {
			throw std::runtime_error("Non-zero byte in type body padding.");
		}
	}

	root->DetectLayout();
}

template <> struct Read<CompileFourCC("TBOD")> {
	static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
		PtrGuard(holder);
		PtrGuard(root);

		std::string buffer;
		rd.ReadContainer(buffer, holder->Size());

		try {
			ParseTypeBodies(reinterpret_cast<const uint8 *>(buffer.data()),
				buffer.size(), root);
		}
		catch (const std::exception &e) {
			printwarning("[Havok] Failed to read type bodies: " << e.what());
		}
	};
};

template <> struct Read<CompileFourCC("TBDY")> : Read<CompileFourCC("TBOD")> {};


template <> struct Read<CompileFourCC("ITEM")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    PtrGuard(holder);
    PtrGuard(root);

    const uint32 numFixups = holder->Size() / sizeof(classEntryFixup);

    rd.ReadContainer(root->classEntries, numFixups);
  };
};

template <> struct Read<CompileFourCC("PTCH")> {
  static auto e(BinReaderRef rd, hkChunk *holder, hkxNewHeader *root) {
    PtrGuard(holder);
    PtrGuard(root);

    if (!root->weldedClassNames.size()) {
      throw std::runtime_error("File is missing type infos.");
    }

    if (!root->layoutDetected) {
      printwarning("[Havok] Could not detect type layout from type bodies "
                   "(TBDY/TBOD), assuming no tail padding reuse.");
    }

    if (root->pointerSize != 8) {
      printwarning("[Havok] Tagfile uses "
                   << int(root->pointerSize)
                   << " byte pointers, pointer patching assumes 8.");
    }

    const size_t endPos = rd.Tell() + holder->Size();

    while (rd.Tell() < endPos) {
      uint32 classNameIndex;
      rd.Read(classNameIndex);

      es::string_view toclassname =
          root->weldedClassNames[classNameIndex - 1].className;

      bool isHKArray = toclassname == "hkArray";
      bool isHKRelArray = toclassname == "hkRelArray";

      uint32 numPointers;
      rd.Read(numPointers);

      for (uint32 t = 0; t < numPointers; t++) {
        uint32 cPointer;
        rd.Read(cPointer);

        if (isHKRelArray) {
          uint32 *retarget =
              reinterpret_cast<uint32 *>(&root->dataBuffer[0] + cPointer);
          const classEntryFixup &xfix = root->classEntries[*retarget];

          uint16 *relRetarget = reinterpret_cast<uint16 *>(retarget);
          *relRetarget = xfix.tag - cPointer;
          *(relRetarget + 1) = xfix.count;
        } else {
          uint64 *retarget =
              reinterpret_cast<uint64 *>(&root->dataBuffer[0] + cPointer);
          const classEntryFixup &xfix = root->classEntries[*retarget];

          *retarget =
              reinterpret_cast<uint64>(xfix.tag + root->dataBuffer.data());

          if (isHKArray) {
            *(retarget + 1) = xfix.count;
          }
        }
      }
    }

    for (auto &f : root->classEntries) {
      const int32 clsID = f.Size() - 1;

      if (clsID < 0) {
        continue;
      }

      es::string_view clName = root->weldedClassNames[clsID].className;
      const JenHash chash(clName);
      CRule rule(root->toolset, root->reusePadding, root->pointerSize);
      hkVirtualClass *cls = hkVirtualClass::Create(chash, rule);

      if (cls) {
        cls->SetDataPointer(&root->dataBuffer[0] + f.tag);
        cls->className = clName;
        cls->AddHash(clName);
        cls->header = root;
        root->virtualClasses.emplace_back(cls);
        cls->Process();
      }
    }

    es::Dispose(root->classEntries);
  };
};

template <uint32 fourcc> constexpr auto make() {
  return std::make_pair(fourcc, Read<fourcc>::e);
}

template <uint32 fourcc> constexpr auto makeSkip() {
  return std::make_pair(fourcc, Read<1>::e);
}

static const std::map<uint32, decltype(&Read<0>::e)> hkChunkRegistry = {
  makeSkip<CompileFourCC("TAG0")>(), //
  makeSkip<CompileFourCC("TPTR")>(), //
  makeSkip<CompileFourCC("TPAD")>(), //
  makeSkip<CompileFourCC("THSH")>(), //
  make<CompileFourCC("TBOD")>(),     //
  make<CompileFourCC("TBDY")>(),     //
  make<CompileFourCC("TYPE")>(),     //
  make<CompileFourCC("INDX")>(),     //
  make<CompileFourCC("SDKV")>(),     //
  make<CompileFourCC("DATA")>(),     //
  make<CompileFourCC("TSTR")>(),     //
  make<CompileFourCC("FSTR")>(),     //
  make<CompileFourCC("TNAM")>(),     //
  make<CompileFourCC("ITEM")>(),     //
  make<CompileFourCC("PTCH")>(),     //
  make<CompileFourCC("TNA1")>(),     //    
	make<CompileFourCC("TST1")>(),     //    
	make<CompileFourCC("FST1")>(),     //    
	make<CompileFourCC("TCRF")>(),     //  *.hkx Type compendium hash
	make<CompileFourCC("TCID")>(),     //  *.compendium hashes
};

void hkChunk::Reorder() {
  FByteswapper(sizeAndFlags);
  sizeAndFlags = ((sizeAndFlags & 0xffffff) - 8) | (sizeAndFlags & 0xff000000);
}

void hkChunk::Read(BinReaderRef rd, hkxNewHeader *root) {
  rd.Read(*this);
  Reorder();

  if (!hkChunkRegistry.count(tag)) {
    auto dec = es::InvalidHeaderError::DecompileFourCC(tag, 4);
    printwarning("[Havok] Unhandled tag chunk: " << dec);
    rd.Skip(Size());
    return;
  }

  hkChunkRegistry.at(tag)(rd, this, root);
}

void hkxNewHeader::Load(BinReaderRef rd) {
  rd.Read(static_cast<hkChunk &>(*this));
  Reorder();

  if (tag != CompileFourCC("TAG0")) {
    throw es::InvalidHeaderError(tag);
  }

  const uint32 fileSize = Size();

  while (rd.Tell() < fileSize) {
    hkChunk curChunk;
	curChunk.Read(rd, this);
  }
}

void hkxNewHeader::DumpClassNames(std::ostream &str) {
  for (auto &cl : weldedClassNames) {
    str << cl.className;

    if (cl.templateArguments.size()) {
      str << '<';

      for (auto &t : cl.templateArguments) {
        if (t.isValue) {
          str << t.argName << " = " << t.argValue << ", ";
        } else {
          str << "typename " << t.argName << " = " << t.argType->className
              << ", ";
        }
      }

      str.seekp(-2, std::ios_base::cur);
      str << '>';
    }

    str << '\n';
  }
}

// Works out how the file lays out classes.
// Class tail padding can vary between Itanium ABI or MSVC style.
void hkxNewHeader::DetectLayout() {
  const size_t numTypes = typeBodies.size();
  uint32 votesReuse = 0;
  uint32 votesNoReuse = 0;
  uint32 ptrSize = 0;

  // A body can omit size/align and just name a parent (typedef-like types),
  // so follow the parent chain until one is found.
  auto resolve = [&](uint32 id, uint32 TypeBody::*member) -> uint32 {
    for (int depth = 0; depth < 32 && id && id < numTypes; depth++) {
      const TypeBody &type = typeBodies[id];

      if (!type.present) {
        break;
      }

      if (type.*member) {
        return type.*member;
      }

      id = type.parent;
    }

    return 0;
  };
  auto hasVtable = [&](uint32 id) {
    for (int depth = 0; depth < 32 && id && id < numTypes; depth++) {
      if (typeBodies[id].present &&
          (typeBodies[id].flags & TypeBody::FLAG_VTABLE)) {
        return true;
      }

      id = typeBodies[id].parent;
    }

    return false;
  };
  auto sizeOf = [&](uint32 id) { return resolve(id, &TypeBody::size); };
  auto alignOf = [&](uint32 id) { return resolve(id, &TypeBody::align); };

  for (size_t id = 1; id < numTypes; id++) {
    const TypeBody &type = typeBodies[id];

    if (!type.present) {
      continue;
    }

    if (!ptrSize && type.GetKind() == TypeBody::KIND_POINTER && type.size) {
      ptrSize = type.size;
    }

    if (type.GetKind() != TypeBody::KIND_RECORD || type.fields.empty() ||
        !type.parent) {
      continue;
    }

    const TypeBody &base = typeBodies[type.parent];

    if (!hasVtable(type.parent)) {
      continue;
    }

    // Needs a base with members of its own, so that the end of its data is
    // known. A bare vptr base gives no information.
    if (!base.present || base.GetKind() != TypeBody::KIND_RECORD ||
        base.fields.empty()) {
      continue;
    }

    uint32 baseDataEnd = 0;
    bool known = true;

    for (auto &f : base.fields) {
      const uint32 fieldSize = sizeOf(f.typeId);

      if (!fieldSize) {
        known = false;
        break;
      }

      baseDataEnd = std::max<uint32>(baseDataEnd, f.offset + fieldSize);
    }

    if (!known) {
      continue;
    }

    const TypeField *first = &type.fields[0];

    for (auto &f : type.fields) {
      if (f.offset < first->offset) {
        first = &f;
      }
    }

    const uint32 align = alignOf(first->typeId);

    if (!align) {
      continue;
    }

    const uint32 paddedEnd = (baseDataEnd + align - 1) / align * align;

    // No room left in the base for this member: no information.
    if (paddedEnd >= base.size || first->offset < paddedEnd) {
      continue;
    }

    if (first->offset < base.size) {
      votesReuse++;
    } else {
      votesNoReuse++;
    }
  }

  pointerSize = ptrSize ? static_cast<uint8>(ptrSize) : 8;

  if (votesReuse || votesNoReuse) {
    layoutDetected = true;
    reusePadding = votesReuse > votesNoReuse;

    if (votesReuse && votesNoReuse) {
      printwarning("[Havok] Mixed layout evidence in type bodies ("
                   << votesReuse << " vs " << votesNoReuse << ").");
    }
  }
}

void hkxNewHeader::DumpTypeBodies(std::ostream &str) {
  for (size_t id = 1; id < typeBodies.size(); id++) {
    const TypeBody &type = typeBodies[id];

    str << '#' << id << ' ';

    if (id - 1 < weldedClassNames.size()) {
      str << weldedClassNames[id - 1].className;
    }

    if (!type.present) {
      str << " (no body)\n";
      continue;
    }

    str << " parent=" << type.parent << " kind=" << type.GetKind()
        << " size=" << type.size << " align=" << type.align << '\n';

    for (auto &f : type.fields) {
      str << "    " << f.name << " @" << f.offset << " : #" << f.typeId
          << '\n';
    }
  }
}
