# ANALOGUE ROOM

**[Windows x64용 Analogue Room 다운로드 (.exe)](https://github.com/diefrau/Analogue-Room/releases/download/v0.2.2/AnalogueRoom-Windows-x64.exe)**

다운로드한 파일을 실행하면 됩니다. 설치 프로그램이나 DAW가 필요하지 않습니다. 비공개 저장소이므로 다운로드하려면 접근 권한이 있는 GitHub 계정으로 로그인해야 합니다.

Analogue Room은 Windows x64에서 실행하는 독립형 악기입니다. C++20과 JUCE 8.0.8을 사용합니다. **AnalogueRoom.exe**를 실행하면 Windows 기본 출력 장치를 사용합니다.

## 연주

- 앱 창을 클릭한 뒤 **A W S E D F T G Y H U J K** 순서로 누르면 C4에서 C5까지 반음 단위로 올라갑니다. 좌우 방향키로 옥타브를 바꿉니다.
- USB MIDI 건반을 연결하고 **Scan MIDI**를 누른 뒤 오른쪽 위 목록에서 장치를 선택합니다. 건반의 벨로시티와 ±2반음 피치 벤드를 지원합니다.
- **Audio...**에서 드라이버 유형, 출력 장치, 샘플레이트, 버퍼 크기를 선택할 수 있습니다. 앱을 다시 실행하면 Windows 기본 장치로 시작합니다.
- **Audio diagnostics**에는 버퍼 주기, 드라이버가 보고하는 출력 지연, 앱의 평균·최대 오디오 처리 시간과 처리 예산 초과 횟수가 표시됩니다. 앱 처리 통계는 장치를 다시 열 때 초기화됩니다. 실제 건반 입력부터 스피커 출력까지의 지연은 루프백 측정이 필요합니다.
- **Presets** 메뉴에서 내장 음색 **Flash Light**, **Lucky Man**, **I Feel Love**를 바로 선택할 수 있습니다. **Init patch**는 음색 설정을 시작 상태로 되돌립니다.
- 창 제목에 현재 프리셋 이름이 표시됩니다. 이름 옆의 **\***는 저장된 설정과 차이가 있음을 뜻하며, 저장하거나 원래 값으로 되돌리면 사라집니다.
- **Save preset**으로 설정을 JSON 파일에 저장하고 **Presets → Load from file...**로 불러옵니다. v1 프리셋의 이펙트 양은 0이며, v1·v2 프리셋의 **Spacing**은 0, **OSC 2 Sync**는 꺼짐으로 적용됩니다. v1–v3 프리셋은 FM과 두 Mod Bus가 꺼진 상태로 불러옵니다.
- **Effects**의 **Chorus**, **Delay**, **Reverb**로 이펙트 양을 조절합니다. **Details**에서 코러스 속도(0.05–5 Hz)와 깊이(0–9 ms), 딜레이 시간(40–1000 ms)과 피드백, 리버브 크기와 댐핑을 조절합니다. **Mix**를 누르면 이펙트 양으로 돌아갑니다. **Master**는 이펙트를 포함한 최종 출력 레벨을 조절합니다.
- **Effects → Rack**은 위에서 아래로 신호가 흐르는 3슬롯 랙입니다. 모듈 왼쪽을 드래그하거나 위·아래 버튼으로 순서를 바꿉니다. **Remove**로 슬롯을 비우고 **Add effect...**에서 코러스·딜레이·리버브 중 아직 장착하지 않은 모듈을 선택합니다. 종류별로 한 개씩 장착할 수 있습니다.
- **Bypass**는 모듈을 장착한 채 신호만 우회합니다. 순서, 빈 슬롯, 바이패스는 프리셋에 저장되며 v6 이전 형식에서는 기존 이펙터가 모두 장착된 상태로 열립니다.
- 새 프리셋에는 이펙트 세부 설정도 저장됩니다. v1–v4 프리셋은 기존의 코러스 속도 0.33 Hz·깊이 3 ms, 딜레이 시간 280 ms·피드백 0.32, 리버브 크기 0.48·댐핑 0.56을 사용합니다.
- v1–v5 프리셋의 랙은 Chorus → Delay → Reverb 순서로 열리며, 각 이펙트는 프리셋에 저장된 Mix 값을 사용합니다.
- **Output waveform**은 이펙트와 **Master**를 적용한 출력 파형을 표시합니다. 왼쪽 채널은 황색, 오른쪽 채널은 하늘색입니다.
- 여러 음을 누르면 가장 최근 음이 울립니다. 그 음을 떼면 이전에 누르고 있는 음으로 돌아갑니다. 음을 겹쳐 누르면 엔벨로프가 이어집니다.
- **Esc** 또는 **Panic**으로 즉시 소리를 끕니다. 노브를 위아래로 드래그해서 조절하고 더블클릭하면 초기값으로 돌아갑니다.

## 소리 만들기

최신 개발 빌드의 **Tine EP** 버튼은 16음 폴리포니 전자피아노로 전환합니다. PC 키보드에서 **A·D·G**를 함께 눌러 C장조 화음을 연주할 수 있습니다. **Bell**은 타격 배음, **Pickup**은 강한 타건의 음색 변화, **Damping**은 건반을 뗀 뒤 감쇠를 조절합니다. MIDI 벨로시티와 서스테인 페달(CC64), 공통 이펙트 랙을 지원합니다. **Analogue**로 모노 신디사이저에 돌아갑니다. 새 프리셋은 선택한 악기와 설정을 저장하고, v1–v7 프리셋은 Analogue로 열립니다.

**Preamp** 체크로 Suitcase 프리앰프를 켜고 끕니다. **Suitcase** 화면에서는 저음·고음 EQ, 트레몰로 속도·깊이와 출력 레벨을 조절합니다. **Soft / Medium / Hard**는 같은 C장조 화음을 벨로시티 32 / 76 / 115로 재생합니다. 프리앰프를 켜기 전후에 같은 버튼을 누르고 **Level trim**으로 비교 음량을 맞출 수 있습니다. 기본 트림은 오프라인 비교의 중간 음역을 기준으로 −1.4 dB입니다. v8 이하 프리셋은 프리앰프가 꺼진 상태로 열립니다.

왼쪽 위 각 줄이 오실레이터 하나입니다. Shape를 0에서 1로 올리면 톱니파에서 사각파로 바뀝니다. Tune은 반음, Level은 각 오실레이터의 믹서 레벨입니다. 오른쪽 Cutoff를 내린 뒤 Contour를 높이면 각 음의 시작에서 필터가 열렸다 닫히는 소리를 들을 수 있습니다. Amp와 Filter의 A·D·S·R은 각각 어택·디케이·서스테인·릴리스입니다. Glide는 이어 누르는 음 사이의 피치 이동을, Vibrato와 LFO rate는 비브라토의 깊이와 속도를 조절합니다.

- **Spacing**으로 좌우 저역통과 래더 필터의 컷오프 간격을 0에서 4옥타브까지 벌립니다. 양수에서는 오른쪽 컷오프가 높고, 음수에서는 왼쪽 컷오프가 높습니다.
- **OSC 2 Sync**를 켜면 OSC 1의 주기가 끝날 때마다 OSC 2의 위상이 초기화됩니다. OSC 1의 Level을 0으로 내려도 싱크가 동작하므로, OSC 2의 Tune을 움직여 싱크 음색을 따로 들을 수 있습니다.
- **Modulation**에서 **OSC 3 to OSC 1 FM**의 깊이를 조절합니다. OSC 3의 파형과 Tune이 음색에 영향을 주며, OSC 3의 Level을 0으로 내려도 FM은 동작합니다. **Oscillators**를 눌러 오실레이터 조작부로 돌아갑니다.
- **Bus 1**과 **Bus 2**는 LFO, 필터 엔벨로프, 벨로시티, MIDI 모듈레이션 휠(CC1)을 피치, 컷오프, 필터 간격, FM 깊이에 연결합니다. **Amount**가 음수면 변화 방향이 반대가 되며, 같은 대상을 선택한 두 버스의 값은 합산됩니다.

## 개발 상태

단일 보이스, PolyBLEP 파형, 노이즈 믹서, 좌우 4단 래더 저역통과 필터, 오실레이터 하드 싱크, FM, Mod Bus 2개와 독립된 두 엔벨로프를 구현했습니다. 입력 이벤트는 오디오 블록 시작 시 반영됩니다. 출력 장치를 선택할 수 있으며 MIDI 입력은 한 번에 한 개를 사용합니다. 코러스·딜레이·리버브의 세부 설정을 조절하고 프리셋에 저장할 수 있습니다.

## 소스 빌드

Visual Studio 2022의 C++ 데스크톱 개발 워크로드, Windows SDK, CMake 3.22 이상, Git을 사용합니다. 프로젝트 루트에서 실행합니다.

```powershell
cmake -S . -B out -G "Visual Studio 17 2022" -A x64
cmake --build out --config Release
ctest --test-dir out -C Release --output-on-failure
```

첫 구성 시 고정된 JUCE 커밋을 받습니다. JUCE 8.0.8이 이미 있다면 첫 명령 끝에 `-DJUCE_SOURCE_DIR="C:/path/to/JUCE"`를 추가합니다. 빌드 결과는 `out/AnalogueRoom_artefacts/Release`에 있습니다.

GitHub Actions의 **Windows build**는 `main` 푸시와 PR에서 Release 빌드와 CTest를 실행하고, 통과한 Windows x64 실행 파일을 빌드 결과물로 첨부합니다.

`Source/AnalogVoice.h`는 오디오 장치와 독립된 음원 엔진입니다. `Source/Main.cpp`는 JUCE 화면, 장치 및 입력 큐를 연결합니다. `Tests/VoiceTests.cpp`는 네 가지 샘플레이트에서 실제 생성 신호와 음표 처리를 검증합니다.

## v0.3 음원 측정

Release 빌드 후 아래 명령으로 음원 기준선을 만듭니다. 렌더러는 빈 폴더에 48 kHz 스테레오 WAV 7개와 노트 타이밍·설정을 담은 `calibration.json`을 기록합니다. 신호는 오실레이터 1의 톱니파, 필터 컷오프·공진·드라이브·좌우 간격, 앰프 엔벨로프를 각각 확인하도록 구성했습니다.

```powershell
.\out\Release\CalibrationRender.exe .\build\calibration\model
python .\Tools\compare_calibration.py .\build\calibration\model --output .\build\calibration\baseline.json
```

다시 측정할 때는 새 출력 폴더와 보고서 파일명을 사용합니다.

실제 악기의 라인 출력을 녹음한 경우 `calibration.json`에 나온 파일명과 설정을 사용합니다. 오실레이터 1은 톱니파로 두고, 나머지 오실레이터와 노이즈의 믹서 레벨은 0으로 설정합니다. 필터 엔벨로프 양, 모듈레이션, 이펙트는 끕니다. A3(220 Hz)를 벨로시티 127로 1초 동안 유지하고, 노트를 떼고 최소 200 ms를 더 녹음합니다. 테스트 파일마다 노트 시작 위치를 맞추고 녹음 게인을 고정합니다.

아래 예에서는 노트 시작이 파일의 150 ms 지점입니다. 비교 도구는 모노·스테레오 16/24/32비트 정수 PCM WAV를 읽으며, 모노 레퍼런스는 모델의 좌우 평균과 비교합니다. 일부 신호만 녹음해도 비교할 수 있습니다.

```powershell
python .\Tools\compare_calibration.py .\build\calibration\model --reference .\reference --reference-note-on-ms 150 --output .\build\calibration\comparison.json
```

보고서에는 지속 구간의 피치, RMS·피크, 어택 첫 40 ms와 릴리스 100–200 ms의 RMS, 기본음 대비 2–8차 배음이 포함됩니다. 레퍼런스가 있으면 모델 값에서 레퍼런스 값을 뺀 차이도 기록합니다. 레벨 차이에는 녹음 게인이 반영되므로 공진과 배음 변화는 기본음 대비 값도 함께 봅니다.

## Tine EP / Suitcase 오프라인 비교

Release 빌드 후 다음 명령으로 저음·중음·고음의 세 가지 MIDI 벨로시티를 비교합니다. 각 건식 WAV와 프리앰프 WAV는 동일한 연주에서 나옵니다. 프리앰프 출력은 건반을 누르고 있는 동안 좌우 평균 에너지가 건식 출력과 같아지도록 RMS를 맞춥니다.

```powershell
.\out\Release\TineCompareRender.exe .\build\tine-comparison\renders
python -B .\Tools\compare_tine.py .\build\tine-comparison\renders --output .\build\tine-comparison\report.json
```

보고서에는 레벨 보정량, 타격·릴리스 RMS, 기본음 대비 배음과 좌우 레벨 변화폭이 나옵니다. 오프라인 렌더러와 앱은 동일한 클린 2밴드 EQ와 광학식 스테레오 트레몰로 근사 모델을 사용합니다. 실기 녹음으로 파라미터를 맞추는 작업은 후속 단계입니다.

Tine EP는 음역과 벨로시티에 따라 해머 접촉 시간과 모드별 감쇠를 바꿉니다. 비교 보고서의 `attackModesDb`와 `heldModesDb`는 기본음의 2.74배·6.90배에 해당하는 진동 모드의 상대 레벨입니다. 이전 렌더 폴더를 `--baseline`으로 넘기면 건식 음색의 전후 차이가 `dryMinusBaseline`에 기록됩니다.
