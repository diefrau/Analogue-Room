# 소스 빌드 및 음원 측정

[← Analogue Room](../README.md)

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
