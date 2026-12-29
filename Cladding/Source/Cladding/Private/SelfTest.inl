// In-game checks, compiled only into scripts/self-test.sh builds. 10 s after a new game starts: paints one of every kind, taking turns through the finishes, takes it off
// the Vault. Save and load, and it checks what the save kept. Ends with "SELFTEST done". Never ship it.
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "FGBuildableSubsystem.h"
#include "FGRecipeManager.h"

struct FCladdingSelfTest
{
    UWorld *World;
    int32 Passes = 0, Failures = 0;
    UClass *Remover = nullptr;

    void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogCladding, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    /** The slots showing one of the finishes, by name, with that finish: "factory" alone when it is painted. */
    static FString Worn(AActor *Of)
    {
        const auto *Body = Cast<UStaticMeshComponent>(Of->GetDefaultSubobjectByName(TEXT("Body")));
        if (!Body)
            return TEXT("no Body");
        TArray<FString> Slots;
        for (const FName Slot : Body->GetMaterialSlotNames())
            if (const FString Name = GetPathNameSafe(Body->GetMaterialByName(Slot)); Name.StartsWith(TEXT("/Cladding/")))
                Slots.Add(Slot.ToString() + TEXT(" ") + FPaths::GetBaseFilename(Name));
        return FString::Join(Slots, TEXT(", "));
    }
    static void Paint(AFGBuildable *Building, UClass *Skin)
    {
        FFactoryCustomizationData Data;
        Data.SkinDesc = Skin;
        Data.NeedsSkinUpdate = true;
        Building->SetCustomizationData_Native(Data);
    }
    void Look(AFGBuildable *Building, const FString &Finish, const TCHAR *When)
    {
        const FString Name = FString::Printf(TEXT("%s %s"), *Building->GetClass()->GetName(), When);
        Check(Building->GetFactorySkinClass_Native() == Cladding::Wearers.FindRef(Building->GetClass()), Name + TEXT(" knows the skins"));
        Check(Finish.IsEmpty() ? !GetNameSafe(Building->GetCustomizationData_Native().SkinDesc).StartsWith(TEXT("SkinDesc_")) || Building->GetCustomizationData_Native().SkinDesc == Remover : Building->GetCustomizationData_Native().SkinDesc == Cladding::Skin(Finish), FString::Printf(TEXT("%s has the skin %s"), *Name, *GetNameSafe(Building->GetCustomizationData_Native().SkinDesc)));
        Check(Worn(Building) == (Finish.IsEmpty() ? FString() : TEXT("factory MI_") + Finish), FString::Printf(TEXT("%s shows [%s]"), *Name, *Worn(Building)));
    }
    void Run()
    {
        Remover = LoadClass<UFGFactoryCustomizationDescriptor_Skin>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Skins/SkinDesc_Remover.SkinDesc_Remover_C"));
        Check(Cladding::Wearers.Num() == 16, FString::Printf(TEXT("%d kinds can wear it"), Cladding::Wearers.Num()));
        // One that is not is gone after a map change, and SML then crashes on it while loading a save.
        for (UFGUnlock *Unlock : UFGSchematic::GetUnlocks(UCladdingSchematic::StaticClass()))
            for (const TSubclassOf<UFGRecipe> &Recipe : CastChecked<UFGUnlockRecipe>(Unlock)->GetRecipesToUnlock())
                Check(Recipe && Recipe->IsRooted(), GetNameSafe(Recipe) + TEXT(" stays loaded"));
        for (const TCHAR *Finish : Cladding::Finishes)
        {
            UClass *Recipe = Cladding::Class(TEXT("Recipe"), Finish);
            Check(Recipe && AFGRecipeManager::Get(World)->IsRecipeAvailable(Recipe), FString(Finish) + TEXT(" is unlocked"));
            Check(Recipe && UFGCustomizationRecipe::GetCustomizationDescriptor(Recipe) == Cladding::Skin(Finish), FString(Finish) + TEXT(" recipe gives its skin"));
            const FText Name = UFGItemDescriptor::GetItemName(Cladding::Skin(Finish)), About = UFGItemDescriptor::GetItemDescription(Cladding::Skin(Finish));
            Check(!Name.IsEmpty() && !About.IsEmpty(), FString::Printf(TEXT("%s is called \"%s\": %s"), Finish, *Name.ToString(), *About.ToString()));
        }
        TArray<FString> Order; // kinds by name take turns through the finishes, the same after loading
        for (const auto &[Wearer, Skins] : Cladding::Wearers)
            Order.Add(Wearer->GetName());
        Order.Sort();
        const auto Turn = [&Order](const UObject *Kind) { return FString(Cladding::Finishes[Order.Find(Kind->GetName()) % UE_ARRAY_COUNT(Cladding::Finishes)]); };
        TArray<AFGBuildable *> Kept;
        for (TActorIterator<AFGBuildable> It(World); It; ++It)
            if (Cladding::Wearers.Contains(It->GetClass()))
                Kept.Add(*It);
        if (Kept.Num())
        {
            Check(Kept.Num() == Cladding::Wearers.Num(), FString::Printf(TEXT("the save kept %d of %d"), Kept.Num(), Cladding::Wearers.Num()));
            for (AFGBuildable *Each : Kept)
                Look(Each, Each->GetClass()->GetName() == TEXT("HyperstorageVault") ? FString() : Turn(Each->GetClass()), TEXT("after loading"));
        }
        else
        {
            double X = 0;
            for (const auto &[Wearer, Skins] : Cladding::Wearers)
            {
                const FTransform At(FVector(X += 3000, 0, 60000));
                UClass *Kind = const_cast<UClass *>(Wearer);
                auto *Building = Cast<AFGBuildable>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Kind, At));
                Check(Building != nullptr, TEXT("built ") + Kind->GetName());
                if (!Building)
                    continue;
                Building->FinishSpawning(At);
                Look(Building, FString(), TEXT("new"));
                Paint(Building, Cladding::Skin(Turn(Kind)));
                Look(Building, Turn(Kind), TEXT("painted"));
                if (Kind->GetName() == TEXT("HyperstorageVault"))
                {
                    Paint(Building, Remover);
                    Look(Building, FString(), TEXT("reset"));
                }
            }
        }
        UE_LOG(LogCladding, Display, TEXT("SELFTEST done: %d passed, %d failed"), Passes, Failures);
    }
};
