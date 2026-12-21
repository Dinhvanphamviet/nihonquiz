import type { AssetMetadata } from "@shared/models";
// Local Japanese TTS recordings generated with Microsoft Haruka Desktop.
export const SCENARIO_ASSETS: AssetMetadata[] = [
  {
    "sha256": "d0250d79204d0474bb619961d06db12919818e83e7160606cc9ebcc972196146",
    "id": "mock-listening-task-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 1065320
  },
  {
    "sha256": "41e38fc720c954697680fcfc8878beb5f55fe729891b5ba5237409d56d412359",
    "id": "mock-listening-points-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 857674
  },
  {
    "sha256": "f31b7bf9457d25f13ea34ba5e9b8141f5778a72d290a4ed508198bb6f60a76e8",
    "id": "mock-listening-outline-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 960298
  },
  {
    "sha256": "1e7805c00e472a369806c8007944400a59ae321a338ecc1de49a53365d21c527",
    "id": "mock-listening-utterance-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 772354
  },
  {
    "sha256": "9ba96be039b2edaaf28d83ed49d9f07f01b5b9d0b6be7f62923414e557cc00ab",
    "id": "mock-listening-quick-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 797270
  },
  {
    "sha256": "8eeeda3c544905a10ab94b31f49b493fc4eaf2a37f45e9454ac25216d24f629a",
    "id": "mock-listening-integrated-v1",
    "kind": "audio",
    "media_type": "audio/wav",
    "byte_size": 1462916
  },
  {
    "sha256": "b5f5a81b90f29f94ec47ec87b31fe22d508d76ac976d43308a9b7356597b882f",
    "id": "mock-station-v1",
    "kind": "image",
    "media_type": "image/svg+xml",
    "byte_size": 1134
  }
];
export const SCENARIO_ASSET_PATHS: Record<string, string> = {
  "mock-listening-task-v1": "./exam-preview/listening-task-v1.wav",
  "mock-listening-points-v1": "./exam-preview/listening-points-v1.wav",
  "mock-listening-outline-v1": "./exam-preview/listening-outline-v1.wav",
  "mock-listening-utterance-v1": "./exam-preview/listening-utterance-v1.wav",
  "mock-listening-quick-v1": "./exam-preview/listening-quick-v1.wav",
  "mock-listening-integrated-v1": "./exam-preview/listening-integrated-v1.wav",
  "mock-station-v1": "./exam-preview/listening-station-v1.svg"
};