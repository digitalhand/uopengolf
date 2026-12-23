// SPDX-License-Identifier: MIT
// OpenGolfAssetNames gives the names Plugins/OpenGolfCourse/Scripts/naming_cases.json lists: the table
// test_asset_naming.py checks asset_naming.py against, so the C++ and Python rules cannot drift apart.
#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "OpenGolfAssetNames.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace AssetNamesTestDetail
{
    using FRow = TArray<TSharedPtr<FJsonValue>>;
    using FRule = TFunction<FString(const FRow&)>;

    int32 Int(const FRow& Row, int32 Index)
    {
        return static_cast<int32>(Row[Index]->AsNumber());
    }

    FString Text(const FRow& Row, int32 Index)
    {
        return Row[Index]->AsString();
    }

    /** The row's arguments as the case's label: segment("hole 17 edge"). */
    FString Describe(const FString& Rule, const FRow& Arguments)
    {
        TArray<FString> Parts;
        for (const TSharedPtr<FJsonValue>& Value : Arguments)
            Parts.Add(Value->Type == EJson::Number ? FString::FromInt(static_cast<int32>(Value->AsNumber())) : TEXT("\"") + Value->AsString() + TEXT("\""));
        return FString::Printf(TEXT("%s(%s)"), *Rule, *FString::Join(Parts, TEXT(", ")));
    }

    /** Each rule naming_cases.json lists, by its asset_naming.py name. */
    TMap<FString, FRule> Rules()
    {
        TMap<FString, FRule> Result;
        Result.Add(TEXT("variant"), [](const FRow& R) { return OpenGolfAssetNames::Variant(Int(R, 0)); });
        Result.Add(TEXT("segment"), [](const FRow& R) { return OpenGolfAssetNames::Segment(Text(R, 0)); });
        Result.Add(TEXT("without_prefix"), [](const FRow& R) { return OpenGolfAssetNames::WithoutPrefix(Text(R, 0)); });
        Result.Add(TEXT("kind_label"), [](const FRow& R) { return OpenGolfAssetNames::KindLabel(*Text(R, 0), Text(R, 1)); });
        Result.Add(TEXT("tile_tag"), [](const FRow& R) { return OpenGolfAssetNames::TileTag(FIntPoint(Int(R, 0), Int(R, 1))); });
        Result.Add(TEXT("tile_mesh"), [](const FRow& R) { return OpenGolfAssetNames::TileMesh(Text(R, 0), FIntPoint(Int(R, 1), Int(R, 2))); });
        Result.Add(TEXT("water_body"), [](const FRow& R) { return OpenGolfAssetNames::WaterBodyLabel(Text(R, 0)); });
        return Result;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAssetNamesTest, "UOpenGolf.Course.AssetNames",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAssetNamesTest::RunTest(const FString& Parameters)
{
    using namespace AssetNamesTestDetail;

    const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("OpenGolfCourse"));
    if (!TestTrue(TEXT("The OpenGolfCourse plugin is loaded"), Plugin.IsValid()))
        return false;
    const FString Path = Plugin->GetBaseDir() / TEXT("Scripts/naming_cases.json");
    FString Json;
    TSharedPtr<FJsonObject> Cases;
    if (!TestTrue(TEXT("naming_cases.json is read"), FFileHelper::LoadFileToString(Json, *Path)) ||
        !TestTrue(TEXT("naming_cases.json parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Cases) && Cases.IsValid()))
        return false;

    const TMap<FString, FRule> Known = Rules();
    for (const auto& Field : Cases->Values)
    {
        // UE 5.9 keys JSON fields by TSharedString; compare and look up as FString.
        const FString Key(Field.Key.ToView());
        if (Key != TEXT("about") && Key != TEXT("constants"))
            TestTrue(FString::Printf(TEXT("The C++ follows the shared rule %s"), *Key), Known.Contains(Key));
    }

    int32 Checked = 0;
    for (const TPair<FString, FRule>& Rule : Known)
    {
        const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
        if (!TestTrue(FString::Printf(TEXT("naming_cases.json has cases for %s"), *Rule.Key), Cases->TryGetArrayField(Rule.Key, Rows)))
            continue;
        for (const TSharedPtr<FJsonValue>& Row : *Rows)
        {
            FRow Arguments = Row->AsArray();
            const FString Expected = Arguments.Pop()->AsString();
            TestEqual(Describe(Rule.Key, Arguments), Rule.Value(Arguments), Expected);
            ++Checked;
        }
    }
    TestTrue(FString::Printf(TEXT("Cases were checked (%d)"), Checked), Checked > 0);

    const TSharedPtr<FJsonObject>* Constants = nullptr;
    if (TestTrue(TEXT("naming_cases.json has the shared folders"), Cases->TryGetObjectField(TEXT("constants"), Constants)))
    {
        TestEqual(TEXT("The generated folder"), FString(OpenGolfAssetNames::GeneratedFolder), (*Constants)->GetStringField(TEXT("generated_folder")));
        TestEqual(TEXT("The water body folder"), FString(OpenGolfAssetNames::WaterBodyFolder), (*Constants)->GetStringField(TEXT("water_body_folder")));
    }
    return true;
}

#endif
