#pragma once

#include "Widgets/Input/NumericTypeInterface.h"

// The Pattern editor must display authored cm/s verbatim, regardless of the
// Editor's project unit preferences. SNumericEntryBox::Label is a LEADING slot,
// not a suffix. Formatting the numeric text is the same approach used by
// Unreal's unit-aware numeric inputs, but with deliberately fixed units.
struct FBarrageFixedCmPerSecondNumericInterface final : TDefaultNumericTypeInterface<float>
{
    virtual FString ToString(const float& Value) const override
    {
        return TDefaultNumericTypeInterface<float>::ToString(Value) + TEXT(" cm/s");
    }

    virtual TOptional<float> FromString(const FString& InString, const float& InExistingValue) override
    {
        FString NumericText = InString;
        NumericText.TrimStartAndEndInline();
        if (NumericText.EndsWith(TEXT("cm/s"), ESearchCase::IgnoreCase))
        {
            NumericText.LeftChopInline(4);
            NumericText.TrimEndInline();
        }
        return TDefaultNumericTypeInterface<float>::FromString(NumericText, InExistingValue);
    }

    virtual bool IsCharacterValid(TCHAR InChar) const override
    {
        return TDefaultNumericTypeInterface<float>::IsCharacterValid(InChar)
            || InChar == TEXT(' ') || InChar == TEXT('c') || InChar == TEXT('C')
            || InChar == TEXT('m') || InChar == TEXT('M') || InChar == TEXT('s')
            || InChar == TEXT('S') || InChar == TEXT('/');
    }
};
