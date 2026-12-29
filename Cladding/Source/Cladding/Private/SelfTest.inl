// In-game checks, compiled only into scripts/self-test.sh builds. 10 s after a new game starts: works out the skins of every building of the game's,
// paints some of each kind, taking turns through the finishes, and takes it off again. Save and load, and it checks what the save kept. Ends with
// "SELFTEST done". Never ship it.
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "FGGameState.h"

struct FCladdingSelfTest : TSharedFromThis<FCladdingSelfTest>
{
    FCladdingSelfTest(UWorld *In) : World(In) {}
    UWorld *World;
    int32 Passes = 0, Failures = 0;
    UClass *Remover = nullptr;
    /** Those with components, those that are actors drawn by the instance manager, and pieces that are not actors at all. */
    TArray<UClass *> Machines, Poles, Pieces;
    TArray<TArray<float>> Coloured;
    TArray<TArray<TPair<UStaticMeshComponent *, UMaterialInterface *>>> Lit;
    TArray<AFGBuildable *> Built;
    /** How big each was, and where its parts stood, before it was painted. */
    TMap<AFGBuildable *, FString> Shape;
    /** Where each piece stood before it was painted. */
    TArray<TArray<FTransform>> Stood;
    TArray<TArray<const FInstanceOwnershipHandle *>> Held;

    void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogCladding, Display, TEXT("SELFTEST %s: %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    void Later(void (FCladdingSelfTest::*Step)())
    {
        FTimerHandle Timer; // the painter goes round in between
        World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateLambda([Self = AsShared(), Step] { ((*Self).*Step)(); }), 3.f, false);
    }
    static int32 Turn(const UObject *Kind) { return GetTypeHash(Kind->GetName()) % Cladding::Loaded.Num(); }
    static FFactoryCustomizationData Skinned(UClass *Skin)
    {
        FFactoryCustomizationData Data;
        Data.SkinDesc = Skin;
        Data.NeedsSkinUpdate = true;
        return Data;
    }
    /** Holds what is shown now against the game's own material with this finish on it, or without for INDEX_NONE. */
    static void Compare(const UMaterialInterface *Shown, const UMaterialInterface *Stock, int32 Finish, int32 &Ours, int32 &Wrong)
    {
        const UMaterialInterface *Cover = Cladding::Covered(Stock, Finish);
        Ours += Cladding::Ours.Contains(Shown);
        Wrong += Shown != (Cover ? Cover : Stock);
    }
    void Look(const FString &Name, int32 Finish, int32 Ours, int32 Wrong)
    {
        Check((Ours > 0) == (Finish != INDEX_NONE) && Wrong == 0, FString::Printf(TEXT("%s shows %s: %d parts of ours, %d wrong"), *Name, Finish == INDEX_NONE ? TEXT("its own") : Cladding::Finishes[Finish], Ours, Wrong));
    }
    void LookAtHandles(const UClass *Kind, const TArray<const FInstanceHandle *> &Handles, int32 Finish, int32 &Ours, int32 &Wrong)
    {
        const TArray<FInstanceData> Parts = Cladding::Parts(Kind);
        for (int32 Index = 0; Index < Handles.Num(); ++Index)
        {
            const ULightweightHierarchicalInstancedStaticMeshComponent *Drawn = Handles[Index]->IsInstanced() ? Handles[Index]->GetInstanceComponent() : nullptr;
            if (!Drawn || !Parts.IsValidIndex(Index) || Drawn->GetStaticMesh() != Parts[Index].StaticMesh)
            {
                ++Wrong;
                continue;
            }
            for (int32 Slot = 0; Slot < Drawn->GetNumMaterials(); ++Slot)
                Compare(Drawn->GetMaterial(Slot), Parts[Index].OverridenMaterials.IsValidIndex(Slot) && Parts[Index].OverridenMaterials[Slot] ? Parts[Index].OverridenMaterials[Slot].Get() : Parts[Index].StaticMesh->GetMaterial(Slot), Finish, Ours, Wrong);
        }
    }
    static FString ShapeOf(const AFGBuildable *Building)
    {
        TArray<FString> All;
        for (const UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
        {
            const auto *Static = Cast<UStaticMeshComponent>(Mesh);
            All.Add(Mesh->GetName() + TEXT(" ") + GetNameSafe(Static ? Static->GetStaticMesh() : nullptr) + TEXT(" ") + Mesh->GetRelativeTransform().ToHumanReadableString() + (Static ? Static->Bounds.GetBox().ToString() : FString()));
        }
        All.Sort();
        return FString::Join(All, TEXT("; "));
    }
    void LookAt(AFGBuildable *Building, int32 Finish, const TCHAR *When)
    {
        if (const FString Now = ShapeOf(Building); Now != Shape.FindOrAdd(Building, Now))
            Check(false, FString::Printf(TEXT("%s changed shape %s: %s, was %s"), *Building->GetClass()->GetName(), When, *Now, *Shape[Building]));
        else
            Check(true, Building->GetClass()->GetName() + TEXT(" keeps its size ") + When);
        int32 Ours = 0, Wrong = 0;
        TArray<UMeshComponent *> Templates;
        UFGBlueprintFunctionLibrary::GetAllMeshComponentsInClass(Building->GetClass(), Templates);
        for (const UMeshComponent *Template : Templates)
            for (const UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
                if (Mesh->GetName() == Template->GetName().Replace(TEXT("_GEN_VARIABLE"), TEXT("")))
                    for (int32 Slot = 0; Slot < Template->GetNumMaterials(); ++Slot)
                        if (Finish == INDEX_NONE || Cladding::Covered(Template->GetMaterial(Slot), Finish)) // lights change theirs as they work
                            Compare(Mesh->GetMaterial(Slot), Finish == INDEX_NONE && !Cladding::Ours.Contains(Mesh->GetMaterial(Slot)) ? Mesh->GetMaterial(Slot) : Template->GetMaterial(Slot), Finish, Ours, Wrong);
        TArray<const FInstanceHandle *> Handles;
        const FInstanceHandleArray All = Building->GetLightweightInstanceHandles();
        for (const FInstanceHandlePtr &Each : All.HandleArray)
            Handles.Add(Each.Get());
        LookAtHandles(Building->GetClass(), Handles, Finish, Ours, Wrong);
        Look(Building->GetClass()->GetName() + TEXT(" ") + When, Finish, Ours, Wrong);
    }
    AFGLightweightBuildableSubsystem *Lightweights() const { return AFGLightweightBuildableSubsystem::Get(World); }
    void LookAt(UClass *Kind, int32 Index, int32 Finish, const TCHAR *When)
    {
        const FRuntimeBuildableInstanceData *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Index);
        const FString Name = FString::Printf(TEXT("%s %d %s"), *Kind->GetName(), Index, When);
        if (!Piece || !Piece->IsValid())
            return Check(false, Name + TEXT(" is there"));
        TArray<const FInstanceHandle *> Handles;
        for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
            Handles.Add(Each.Get());
        int32 Ours = 0, Wrong = 0;
        LookAtHandles(Kind, Handles, Finish, Ours, Wrong);
        Look(Name, Finish, Ours, Wrong);
        // A hit on it has to lead back to it, or it can no longer be aimed at.
        const FVector At = Handles[0]->GetWorldTransform().TransformPosition(Handles[0]->GetInstanceComponent()->GetStaticMesh()->GetBounds().Origin);
        FHitResult Hit;
        FInstanceHandle Found;
        FLightweightBuildableInstanceRef Ref;
        const bool bHit = World->LineTraceSingleByChannel(Hit, At + FVector(13, 17, 3000), At + FVector(13, 17, -3000), ECC_Visibility) && AAbstractInstanceManager::GetInstanceManager(World)->ResolveHit(Hit, Found) && AFGLightweightBuildableSubsystem::ResolveLightweightInstance(Found, Ref);
        Check(bHit && Found.GetHandleID() == Handles[0]->GetHandleID() && Found.GetInstanceComponent() == Handles[0]->GetInstanceComponent(), Name + TEXT(" can be aimed at"));
    }

    void Survey()
    {
        auto &Assets = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
        TArray<FAssetData> All;
        for (const TCHAR *Folder : {TEXT("/Game/FactoryGame/Buildable"), TEXT("/Game/FactoryGame/Prototype/Buildable")})
            Assets.GetAssetsByPath(Folder, All, true);
        int32 Kinds = 0;
        TArray<FString> Not;
        for (const FAssetData &Each : All)
            if (const FString Name = Each.AssetName.ToString(); Name.StartsWith(TEXT("Build_")))
                if (UClass *Kind = LoadClass<AFGBuildable>(nullptr, *(Each.PackageName.ToString() + TEXT(".") + (Name.EndsWith(TEXT("_C")) ? Name : Name + TEXT("_C")))))
                {
                    ++Kinds;
                    if (!Cladding::SkinsFor(Kind))
                        Not.Add(Kind->GetName());
                }
        Check(Kinds > 500 && Not.Num() < Kinds / 5, FString::Printf(TEXT("%d of %d kinds can wear them"), Kinds - Not.Num(), Kinds));
        for (int32 First = 0; First < Not.Num(); First += 6)
            UE_LOG(LogCladding, Display, TEXT("SELFTEST cannot: %s"), *FString::Join(TArray<FString>(Not.GetData() + First, FMath::Min(6, Not.Num() - First)), TEXT(" ")));
    }
    void Run()
    {
        Remover = LoadClass<UFGFactoryCustomizationDescriptor_Skin>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Skins/SkinDesc_Remover.SkinDesc_Remover_C"));
        const auto Load = [this](TArray<UClass *> &To, std::initializer_list<const TCHAR *> Paths) {
            for (const TCHAR *Path : Paths)
            {
                UClass *Kind = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/%s.%s_C"), Path, *FPaths::GetCleanFilename(Path)));
                Check(Kind != nullptr, FString(TEXT("found ")) + Path);
                if (Kind)
                    To.Add(Kind);
            }
        };
        Load(Machines, {TEXT("Buildable/Factory/ConstructorMk1/Build_ConstructorMk1"), TEXT("Buildable/Factory/StorageContainerMk1/Build_StorageContainerMk1"), TEXT("Buildable/Factory/GeneratorCoal/Build_GeneratorCoal"), TEXT("Buildable/Factory/ResourceSink/Build_ResourceSink")});
        if (FModuleManager::Get().IsModuleLoaded(TEXT("Hyperstorage"))) // only if that mod is here too
            for (const TCHAR *Name : {TEXT("HyperstorageVault"), TEXT("HyperstorageTankSmall"), TEXT("HyperstorageTankOil")})
            {
                UClass *Kind = FindObject<UClass>(nullptr, *FString::Printf(TEXT("/Script/Hyperstorage.%s"), Name));
                Check(Kind != nullptr, FString(TEXT("found ")) + Name);
                if (Kind)
                    Machines.Add(Kind);
            }
        for (const TCHAR *Tier : {TEXT(""), TEXT("Mk1"), TEXT("Flux")}) // and Hypermachines' sink, whose drum moves
            if (UClass *Kind = LoadClass<AFGBuildable>(nullptr, *FString::Printf(TEXT("/Hypermachines/Build_HyperAwesomeSink%s.Build_HyperAwesomeSink%s_C"), Tier, Tier), nullptr, LOAD_Quiet | LOAD_NoWarn))
                Machines.Add(Kind);
        Load(Poles, {TEXT("Buildable/Factory/PowerPoleMk1/Build_PowerPoleMk1"), TEXT("Buildable/Factory/CA_Splitter/Build_ConveyorAttachmentSplitter")});
        Load(Pieces, {TEXT("Buildable/Building/Foundation/Build_Foundation_8x4_01"), TEXT("Buildable/Building/Wall/Build_Wall_8x4_01"), TEXT("Buildable/Building/Wall/ConcreteWallSet/Build_Wall_Concrete_8x4"), TEXT("Buildable/Building/Foundation/Build_PillarMiddle")});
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
        TArray<UClass *> Actors = Machines;
        Actors.Append(Poles);
        for (TActorIterator<AFGBuildable> It(World); It; ++It)
            if (Actors.Contains(It->GetClass()) && It->GetActorLocation().Z > 50000)
                Built.Add(*It);
        if (Built.Num())
        {
            Check(Built.Num() == Actors.Num() * 2, FString::Printf(TEXT("the save kept %d of %d"), Built.Num(), Actors.Num() * 2));
            return Loaded();
        }
        Survey();
        double X = 0;
        for (UClass *Kind : Actors)
            for (int32 Copy = 0; Copy < 2; ++Copy)
            {
                const FTransform At(FVector(X += 5000, 0, 60000));
                auto *Building = Cast<AFGBuildable>(AFGBuildableSubsystem::Get(World)->BeginSpawnBuildable(Kind, At));
                Check(Building != nullptr, TEXT("built ") + Kind->GetName());
                if (!Building)
                    continue;
                Building->FinishSpawning(At);
                Check(Building->GetFactorySkinClass_Native() && Building->GetFactorySkinClass_Native() == Cladding::SkinsFor(Kind), Kind->GetName() + TEXT(" knows the skins"));
                Built.Add(Building);
            }
        for (const int32 Number : {NAME_NO_NUMBER_INTERNAL, NAME_EXTERNAL_TO_INTERNAL(2)}) // the game crashes on a painted mesh whose name ends in a number
        {
            FInstanceData Part = Cladding::Parts(Pieces[0])[0];
            auto *Mesh = NewObject<UStaticMesh>(GetTransientPackage(), FName(TEXT("SM_CladdingTest"), Number));
            Mesh->SetStaticMaterials(Part.StaticMesh->GetStaticMaterials());
            Part.StaticMesh = Mesh;
            Check((Cladding::Materials(Part, 0) != Part.OverridenMaterials) == (Number == NAME_NO_NUMBER_INTERNAL), Mesh->GetName() + TEXT(" is painted only if it is safe"));
        }
        // Four of each: one stays plain, one is painted, one is painted and cleaned, one is painted twice.
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
            {
                FRuntimeBuildableInstanceData Piece;
                Piece.Transform = FTransform(FRotator(0, 30 * Copy, 0), FVector(X += 5000, 0, 60000));
                Piece.BuiltWithRecipe = Lightweights()->GetBuiltWithRecipeForBuildableClass(Kind);
                if (!Piece.BuiltWithRecipe)
                    Piece.BuiltWithRecipe = Cladding::Class(TEXT("Recipe"), Cladding::Finishes[0]); // any will do for a test
                Check(Lightweights()->AddFromBuildableInstanceData(Kind, Piece) == Copy, FString::Printf(TEXT("built %s %d"), *Kind->GetName(), Copy));
            }
        Later(&FCladdingSelfTest::Paint);
    }
    void Paint()
    {
        for (AFGBuildable *Building : Built)
        {
            LookAt(Building, INDEX_NONE, TEXT("new"));
            Building->SetCustomizationData_Native(Skinned(Cladding::Loaded[Turn(Building->GetClass())].Skin));
        }
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
            {
                LookAt(Kind, Copy, INDEX_NONE, TEXT("new"));
                TArray<FTransform> &Places = Stood.AddDefaulted_GetRef();
                auto &Handles = Held.AddDefaulted_GetRef();
                if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
                    for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
                    {
                        Places.Add(Each->GetWorldTransform());
                        Handles.Add(Each.Get());
                    }
                if (Copy)
                    Lightweights()->SetCustomizationDataOnInstance(Kind, Skinned(Cladding::Loaded[Turn(Kind)].Skin), Copy);
                Coloured.Add(Colours(Kind, Copy));
                Check(!Copy || Coloured.Last().ContainsByPredicate([](float Each) { return Each != 0; }), FString::Printf(TEXT("%s %d has colours"), *Kind->GetName(), Copy));
            }
        Later(&FCladdingSelfTest::Clean);
    }
    void Clean()
    {
        for (int32 Index = 0; Index < Built.Num(); ++Index)
        {
            LookAt(Built[Index], Turn(Built[Index]->GetClass()), TEXT("painted"));
            Lit.Add(Light(Built[Index]));
            if (Index % 2)
                Built[Index]->SetCustomizationData_Native(Skinned(Remover));
        }
        int32 Row = 0;
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy, ++Row)
            {
                LookAt(Kind, Copy, Copy ? Turn(Kind) : INDEX_NONE, TEXT("painted"));
                bool bSame = true;
                if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
                    for (int32 Part = 0; Part < Piece->Handles.Num(); ++Part)
                        bSame &= Piece->Handles[Part].Get() == Held[Row][Part] && Piece->Handles[Part]->GetWorldTransform().Equals(Stood[Row][Part], .01);
                Check(bSame, FString::Printf(TEXT("%s %d stayed where it was"), *Kind->GetName(), Copy));
                Check(Coloured[Row] == Colours(Kind, Copy), FString::Printf(TEXT("%s %d kept its colours painted"), *Kind->GetName(), Copy));
                if (Copy > 1)
                    Lightweights()->SetCustomizationDataOnInstance(Kind, Skinned(Copy == 2 ? Remover : Cladding::Loaded[(Turn(Kind) + 1) % Cladding::Loaded.Num()].Skin), Copy);
                Coloured[Row] = Colours(Kind, Copy);
            }
        Later(&FCladdingSelfTest::Finish);
    }
    void Finish()
    {
        for (int32 Index = 0; Index < Built.Num(); ++Index)
        {
            LookAt(Built[Index], Index % 2 ? INDEX_NONE : Turn(Built[Index]->GetClass()), TEXT("cleaned"));
            Same(Lit[Index], Index % 2 ? TEXT("after a reset") : TEXT("while painted"));
        }
        int32 Row = 0;
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy, ++Row)
            {
                LookAt(Kind, Copy, Wears(Kind, Copy), TEXT("cleaned"));
                Check(Coloured[Row] == Colours(Kind, Copy), FString::Printf(TEXT("%s %d kept its colours cleaned"), *Kind->GetName(), Copy));
            }
        for (int32 Index = 0; Index < Machines.Num() * 2; ++Index)
            TryOn(Built[Index], Index % 2 ? INDEX_NONE : Turn(Built[Index]->GetClass()));
        Done();
    }
    /** The swatch colours of a piece that the instance manager draws, which its instances carry. */
    TArray<float> Colours(UClass *Kind, int32 Copy)
    {
        TArray<float> All;
        if (const auto *Piece = Lightweights()->GetRuntimeDataForBuildableClassAndIndex(Kind, Copy))
            for (const FInstanceOwnerHandlePtr &Each : Piece->Handles)
                if (const auto *Drawn = Each && Each->IsInstanced() ? Each->GetInstanceComponent() : nullptr)
                    for (int32 At = 0; At < Drawn->NumCustomDataFloats; ++At)
                        All.Add(Drawn->PerInstanceSMCustomData[Each->GetHandleID() * Drawn->NumCustomDataFloats + At]);
        return All;
    }
    using FColours = TArray<TPair<UStaticMeshComponent *, UMaterialInterface *>>;
    /** The lamps on a mod's ports and a tank's gauges, which no finish changes. One that shows a fluid has a material of its own; the others get one their class lacks, as a port with a rule does. */
    static FColours Light(AFGBuildable *Building)
    {
        FColours All;
        for (auto *Mesh : TInlineComponentArray<UStaticMeshComponent *>(Building))
            if (Mesh->GetName().EndsWith(TEXT("Light")) || Mesh->GetName().StartsWith(TEXT("Gauge")) || Mesh->GetName().StartsWith(TEXT("Band")))
            {
                if (!Mesh->GetMaterial(0)->IsA<UMaterialInstanceDynamic>())
                    Mesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")));
                All.Emplace(Mesh, Mesh->GetMaterial(0));
            }
        return All;
    }
    void Same(const FColours &Before, const TCHAR *When)
    {
        for (const auto &[Mesh, Material] : Before)
            Check(Mesh->GetMaterial(0) == Material, FString::Printf(TEXT("%s %s kept its %s %s"), *Mesh->GetOwner()->GetClass()->GetName(), *Mesh->GetName(), Material->IsA<UMaterialInstanceDynamic>() ? TEXT("fluid") : TEXT("colour"), When));
    }
    /** Aiming the Customizer at a building shows another finish on it, moving parts and all; aiming away and putting it away both bring back its own look. */
    void TryOn(AFGBuildable *Building, int32 Finish)
    {
        auto *Buildings = AFGBuildableSubsystem::Get(World);
        const FString Name = Building->GetClass()->GetName();
        Check(Buildings->mPreviewSkinsOnBuildablesList.Contains(Building->GetClass()), Name + TEXT(" is tried on itself, not on a copy that stands still"));
        const FColours Before = Light(Building);
        const int32 Other = (Turn(Building->GetClass()) + 1) % Cladding::Loaded.Num();
        for (const bool bAway : {false, true})
        {
            FFactoryCustomizationData Data = Skinned(Cladding::Loaded[Other].Skin);
            Data.Initialize(World->GetGameState<AFGGameState>()); // as the build gun does: without its colours it is passed over
            Buildings->ApplyCustomizationPreview(Building, Data);
            LookAt(Building, Other, TEXT("tried on"));
            if (bAway)
                Buildings->ClearAllCustomizationPreviews();
            else
                Buildings->ClearCustomizationPreview(Building);
            LookAt(Building, Finish, bAway ? TEXT("with the gun put away") : TEXT("aimed away from"));
        }
        Same(Before, TEXT("after previews"));
    }
    static int32 Wears(UClass *Kind, int32 Copy) { return Copy == 1 ? Turn(Kind) : Copy == 3 ? (Turn(Kind) + 1) % Cladding::Loaded.Num() : INDEX_NONE; }
    void Loaded()
    {
        for (AFGBuildable *Building : Built)
            LookAt(Building, FMath::RoundToInt(Building->GetActorLocation().X / 5000) % 2 ? Turn(Building->GetClass()) : INDEX_NONE, TEXT("after loading"));
        for (UClass *Kind : Pieces)
            for (int32 Copy = 0; Copy < 4; ++Copy)
                LookAt(Kind, Copy, Wears(Kind, Copy), TEXT("after loading"));
        // Taking one away moves the last of its kind into its place.
        for (UClass *Kind : Pieces)
        {
            Lightweights()->RemoveByInstanceIndex(Kind, 1);
            LookAt(Kind, 3, Wears(Kind, 3), TEXT("with another gone"));
        }
        Done();
    }
    void Done() { UE_LOG(LogCladding, Display, TEXT("SELFTEST done: %d passed, %d failed"), Passes, Failures); }
};
