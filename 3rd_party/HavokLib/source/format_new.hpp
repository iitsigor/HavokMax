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

#pragma once
#include "datas/bincore_fwd.hpp"
#include "hklib/hk_packfile.hpp"

#define hkHederTAG 0x30474154

struct hkxNewHeader;

struct hkChunk {
  uint32 sizeAndFlags;
  uint32 tag;

  void Reorder();
  uint32 Size() const { return sizeAndFlags & 0xffffff; }
  bool IsSubChunk() const { return (sizeAndFlags & 0x40000000) != 0; }
  void Read(BinReaderRef rd, hkxNewHeader *root);
};

struct ClassName;

struct ClassTemplateArgument {
  es::string_view argName;
  ClassName *argType = nullptr; // type arguments only
  bool isValue = false;
  int64 argValue = 0;
};

struct ClassName {
  es::string_view className;
  std::vector<ClassTemplateArgument> templateArguments;
};

struct classEntryFixup : hkChunk {
  uint32 count;
};

struct TypeField {
	es::string_view name;
	uint16 flags;
	uint16 offset; // absolute offset inside the object, not relative to parent
	uint32 typeId;
};


// Body of a type
struct TypeBody {
	enum : uint32 { KIND_MASK = 0xF, KIND_POINTER = 6, KIND_RECORD = 7 };
	enum : uint32 { FLAG_VTABLE = 0x80 };

	bool present = false;
	uint32 parent = 0;
	uint32 format = 0;
	uint32 subtype = 0;
	uint32 version = 0;
	uint32 size = 0;
	uint32 align = 0;
	uint32 flags = 0;
	std::vector<TypeField> fields; // data members only

	uint32 GetKind() const { return format & KIND_MASK; }
};

struct hkxNewHeader : IhkPackFile, hkChunk {
  using StrVec = std::vector<es::string_view>;
  hkToolset toolset;
  uint64 tcmHash;
  std::string sourceFilePath; // for type compendiums
  std::string dataBuffer;
  std::string classNamesBuffer;
  std::string memberNamesBuffer;

  StrVec classNames;
  StrVec memberNames;
  std::vector<ClassName> weldedClassNames;
  std::vector<classEntryFixup> classEntries;
  VirtualClasses virtualClasses;

  std::vector<TypeBody> typeBodies;
  uint32 typeBodyOffset = 0;
  bool layoutDetected = false;
  bool reusePadding = false;
  uint8 pointerSize = 8;

  VirtualClasses &GetAllClasses() override { return virtualClasses; }
  hkToolset GetToolset() const override { return toolset; }
  void Load(BinReaderRef rd);
  void DumpClassNames(std::ostream &str);
  void DumpTypeBodies(std::ostream &str);
  void DetectLayout();
};
