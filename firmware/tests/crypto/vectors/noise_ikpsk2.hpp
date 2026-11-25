#pragma once

// Generated from published files, fetched 2026-11-24. Do not edit by hand.
//   https://raw.githubusercontent.com/haskell-cryptography/cacophony/master/vectors/cacophony.txt
//     sha256 3bde7c09a6f349ee11c825c50fcc02649f8f02a47c857a459206b357f9386cae
//   https://www.rfc-editor.org/rfc/rfc8439.txt section 2.8.2
//     sha256 25bef70fbf7a07ff45c2fe4cb7c6ce954eac687413d8610603268b4e4415324c

namespace noise_vectors {

inline constexpr char kRfcPlain[] =
    "4c616469657320616e642047656e746c656d656e206f662074686520636c617373206f66202739393a20496620492063"
    "6f756c64206f6666657220796f75206f6e6c79206f6e652074697020666f7220746865206675747572652c2073756e73"
    "637265656e20776f756c642062652069742e";
inline constexpr char kRfcAad[] =
    "50515253c0c1c2c3c4c5c6c7";
inline constexpr char kRfcKey[] =
    "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f";
inline constexpr char kRfcNonce[] =
    "070000004041424344454647";
inline constexpr char kRfcCipher[] =
    "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b"
    "1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
    "3ff4def08e4b7a9de576d26586cec64b6116";
inline constexpr char kRfcTag[] =
    "1ae10b594f09e26a7e902ecbd0600691";
inline constexpr char kPrologue[] =
    "4a6f686e2047616c74";
inline constexpr char kPsk[] =
    "54686973206973206d7920417573747269616e20706572737065637469766521";
inline constexpr char kInitStatic[] =
    "e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1";
inline constexpr char kInitEphemeral[] =
    "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a";
inline constexpr char kInitRemoteStatic[] =
    "31e0303fd6418d2f8c0e78b91f22e8caed0fbe48656dcf4767e4834f701b8f62";
inline constexpr char kRespStatic[] =
    "4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893";
inline constexpr char kRespEphemeral[] =
    "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b";
inline constexpr char kHandshakeHash[] =
    "ed837c9084f2f0333a7ec60b9bcacd9921394858de8ced118b5966d1147ba390084dab42326c565a309c29317a6079be"
    "30aa1d790d25a517b43287426cb1d36a";
struct Message {
    const char* payload;
    const char* ciphertext;
};
inline constexpr Message kMessages[] = {
    {"4c756477696720766f6e204d69736573",
     "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944b6fe0240b839afac809de1630eaf99d8f9b941394f0512c0554633bbb021d15176135c0a20e7fdb9a9ed066f22f054b47625b1d5061cb27d6a17f053273db7c25216a5addc506ee321bc0618feb5849d"},
    {"4d757272617920526f746862617264",
     "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088438f627e69fc120006f746b9d420bf4056cf8481ab32d9e904ffaeeaa56a5290"},
    {"462e20412e20486179656b",
     "07fc0034398a5f1010322be193d62f94bebf2948a20b3e15d681fe"},
    {"4361726c204d656e676572",
     "2ea5400f5b8a16971c8b67bde75aeb7987d454b1c0beeb2566932d"},
    {"4a65616e2d426170746973746520536179",
     "96eef918ef51639fc0e156da1823c4f71b33fac5af983f5da9384f7da20d86ed91"},
    {"457567656e2042f6686d20766f6e2042617765726b",
     "f02766a56496e1fbf32e05274baebf6d693c8f3e4c6e0dc7ebdc5ac170f15dae433b92f469"},
};

}  // namespace noise_vectors
