#include "Misc/AutomationTest.h"
#include "../BarrageFixedSpeedNumericInterface.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBarrage65InlineSpeedUnitText,
    "Barrage.Editor.UX.CustomSpeedInlineCmPerSecond",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBarrage65InlineSpeedUnitText::RunTest(const FString&)
{
    FBarrageFixedCmPerSecondNumericInterface Units;
    const FString Displayed = Units.ToString(250.0f);
    TestTrue(TEXT("cm/s appended inside numeric value text"), Displayed.EndsWith(TEXT(" cm/s")));
    TestTrue(TEXT("250 is not multiplied to 25000"), Displayed.StartsWith(TEXT("250")));
    const TOptional<float> WithSuffix = Units.FromString(TEXT("250.0 cm/s"), 100.0f);
    TestTrue(TEXT("Suffix parses"), WithSuffix.IsSet());
    if (WithSuffix.IsSet()) TestEqual(TEXT("250 cm/s round trips"), WithSuffix.GetValue(), 250.0f);
    const TOptional<float> BareNumber = Units.FromString(TEXT("1000"), 100.0f);
    TestTrue(TEXT("Bare numeric input parses"), BareNumber.IsSet());
    if (BareNumber.IsSet()) TestEqual(TEXT("Raw cm/s not converted"), BareNumber.GetValue(), 1000.0f);
    return true;
}
#endif
