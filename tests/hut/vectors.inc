// Made by tests/hut/make_vectors.py from server/blaze/tdf.py. Do not edit.

struct Vector {
  const char* name;
  const char* hex;
  const char* dump;
};
inline const Vector kVectors[] = {
    {"ints", "a504100000a504110001a504120041a50413003fa50414008001a5041500c001a50416008101a5041700a80fa5041800e80fa50419008080808010a50450008080808020a504510080808080808080808001a5045200bfffffffffffffffff01a5045300c0808080808080808002", R"DUMP(I000 int 0
I001 int 1
I002 int -1
I003 int 63
I004 int 64
I005 int -64
I006 int 65
I007 int 1000
I008 int -1000
I009 int 2147483648
I010 int 4294967296
I011 int 4611686018427387904
I012 int 9223372036854775807
I013 int -9223372036854775808)DUMP"},
    {"strings", "cd0411010100cd0412010461626300cd0413010e68c3a96c6c6f2077c3b6726c6400cd041401056974277300cd04150109736179202268692200cd0416010c697427732022626f74682200cd0417010c74616209686572650a6e6c00cd0418010b6261636b5c736c61736800", R"DUMP(S001 string ''
S002 string 'abc'
S003 string 'héllo wörld'
S004 string "it's"
S005 string 'say "hi"'
S006 string 'it\'s "both"'
S007 string 'tab\there\nnl'
S008 string 'back\\slash')DUMP"},
    {"blobs", "890411020089041202040001ff7f", R"DUMP(B001 blob 
B002 blob 0001ff7f)DUMP"},
    {"structs", "cf4411038618610005a6ebb203ae5e4001026b00da1b00004300ebaeba0104656e640000cf44120300", R"DUMP(ST01 struct
  AAAA int 5
  INNR struct
    KEY string 'k'
    VAL int -3
  ZZZZ string 'end'
ST02 struct)DUMP"},
    {"lists", "b1041104000501020344b0c508b10412040000b1041304010302610004622062000100b10414040303bee940000100bee9400002d37bc0010278000000b1041504020200026162b10416040703020102000143b10417040902000000010203b10418040300", R"DUMP(L001 list [1, 2, 3, -4, 70000]
L002 list []
L003 list ['a', 'b b', '']
L004 list of 3 structs
  [0]
    ONE int 1
  [1]
    ONE int 2
    TWO string 'x'
  [2]
L005 list [b'', b'ab']
L006 list [[1, 2], [], [-3]]
L007 list [(0, 0, 0), (1, 2, 3)]
L008 list of 0 structs)DUMP"},
    {"maps", "b50411050001020102610002026200b5041205010100b5041305010302026b0086184000018a2880010474776f000002650000b504140501000202780041027900808080808040", R"DUMP(M001 map [(1, 'a'), (2, 'b')]
M002 map []
M003 map [('k', [Field(tag='AAA', type=0, value=1, extra=None), Field(tag='BBB', type=1, value='two', extra=None)]), ('e', [])]
M004 map [('x', -1), ('y', 1099511627776)])DUMP"},
    {"unions", "d504110600da1b35039f486701054e616d6500e35a64004500d50412067fd504130603bb5b400007d504140601d38d0001027400", R"DUMP(U001 union member 0
  VALU struct
    GTAG string 'Name'
    XUID int -5
U002 union (unset)
U003 union member 3
  NUM int 7
U004 union member 1
  TXT string 't')DUMP"},
    {"unionlist", "a2e97404030300da1b3503a700000001c2fcb4000200007f0100", R"DUMP(HNET list of 3 structs
  [0] union member 0
    VALU struct
      IP int 1
      PORT int 2
  [1] union member 127
  [2] union member 1)DUMP"},
    {"ids", "a6c41107030142ac04a6c4120700be941109034405bf4411080102", R"DUMP(IL01 int list [1, -2, 300]
IL02 int list []
OI01 object id (3, -4, 5)
OT01 object type (1, 2))DUMP"},
    {"floats", "9acd110a3fc000009acd120a3dcccccd9acd130a000000009acd140ac0490fdb9acd150a42f6e979", R"DUMP(FLT1 float 1.5
FLT2 float 0.10000000149011612
FLT3 float 0.0
FLT4 float -3.1415927410125732
FLT5 float 123.45600128173828)DUMP"},
    {"nestedlists", "ba5cf404040200020102000149", R"DUMP(NEST list [[1, 2], [-9]])DUMP"},
    {"empty", "", R"DUMP()DUMP"},
    {"depth32", "92597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970030000000000000000000000000000000000000000000000000000000000000000", R"DUMP(DEEP struct
  DEEP struct
    DEEP struct
      DEEP struct
        DEEP struct
          DEEP struct
            DEEP struct
              DEEP struct
                DEEP struct
                  DEEP struct
                    DEEP struct
                      DEEP struct
                        DEEP struct
                          DEEP struct
                            DEEP struct
                              DEEP struct
                                DEEP struct
                                  DEEP struct
                                    DEEP struct
                                      DEEP struct
                                        DEEP struct
                                          DEEP struct
                                            DEEP struct
                                              DEEP struct
                                                DEEP struct
                                                  DEEP struct
                                                    DEEP struct
                                                      DEEP struct
                                                        DEEP struct
                                                          DEEP struct
                                                            DEEP struct
                                                              DEEP struct)DUMP"},
};

struct ErrorVector {
  const char* name;
  const char* hex;
  const char* message;
};
inline const ErrorVector kErrorVectors[] = {
    {"tag_cut", "8628", R"DUMP(TDF ends early)DUMP"},
    {"tag_only", "8628c0", R"DUMP(TDF ends early)DUMP"},
    {"int_no_value", "8628c000", R"DUMP(TDF ends early)DUMP"},
    {"int_continues", "8628c00080", R"DUMP(TDF ends early)DUMP"},
    {"string_short", "8628c001056162", R"DUMP(TDF count 5 with 2 bytes left)DUMP"},
    {"blob_short", "8628c002046162", R"DUMP(TDF count 4 with 2 bytes left)DUMP"},
    {"string_count_negative", "8628c00141", R"DUMP(TDF count -1 with 0 bytes left)DUMP"},
    {"struct_no_end", "8628c003", R"DUMP(TDF struct without its end)DUMP"},
    {"struct_field_then_nothing", "8628c0039259800001", R"DUMP(TDF struct without its end)DUMP"},
    {"list_count_large", "8628c00400a80f01", R"DUMP(TDF count 1000 with 1 bytes left)DUMP"},
    {"list_ends", "8628c00400030102", R"DUMP(TDF count 3 with 2 bytes left)DUMP"},
    {"map_count_large", "8628c005010132016100", R"DUMP(TDF count 50 with 3 bytes left)DUMP"},
    {"int_list_count_large", "8628c0070901", R"DUMP(TDF count 9 with 1 bytes left)DUMP"},
    {"depth33", "925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003925970039259700392597003000000000000000000000000000000000000000000000000000000000000000000", R"DUMP(TDF nested too deep)DUMP"},
    {"varint_11_bytes", "8628c0008080808080808080808001", R"DUMP(TDF integer too long)DUMP"},
    {"unknown_field_type", "8628c00b01", R"DUMP(unknown TDF type 11 at 3)DUMP"},
    {"unknown_element_type", "8628c004630101", R"DUMP(unknown TDF type 99 at 5)DUMP"},
    {"float_cut", "8628c00a3fc0", R"DUMP(TDF ends early)DUMP"},
    {"union_no_field", "8628c00602", R"DUMP(TDF ends early)DUMP"},
    {"object_id_short", "8628c0090102", R"DUMP(TDF ends early)DUMP"},
    {"union_list_ends", "a2e974040301008628c00001", R"DUMP(TDF struct without its end)DUMP"},
    {"nested_lists_deep", "8628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c00404018628c0040401", R"DUMP(unknown TDF type 134 at 7)DUMP"},
};
