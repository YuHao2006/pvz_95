#pragma once
#include "Lawn/System/Music.h"
#include "Lawn/Widget/CreditScreen.h"
#include "SexyAppFramework/sound/SoundInstance.h"

// Include after the ImageRuntimeTests game headers. Actual resource groups,
// animation definitions and silent sound playback must already be available.
inline void CheckStepCueEvents(LawnApp& app)
{
    using namespace Sexy;
    const auto require=[](bool value,const char* message) {
        if(!value)throw std::runtime_error(message);
    };
    require(!app.mBoard&&!app.mSeedChooserScreen&&!app.mCreditScreen,
        "Cue interval fixture requires no existing Board, chooser or Credits");
    DummyMusicInterface backend;
    Music music;music.mMusicInterface=&backend;music.SetMusicDisabled(true);
    TodFoley foley;
    PoolEffect pool;pool.PoolEffectInitialize();
    PlayerInfo profile;ZenGarden garden;
    struct Restore {
        LawnApp& app;PlayerInfo* player=app.mPlayerInfo;ZenGarden* garden=app.mZenGarden;
        Music* music=app.mMusic;TodFoley* foley=app.mSoundSystem;PoolEffect* pool=app.mPoolEffect;
        GameMode mode=app.mGameMode;GameScenes scene=app.mGameScene;
        std::int64_t application=app.mApplicationTimeNs;
        std::uint64_t targetInterval=app.mFrameTiming.mIntervalNs;
        bool mute=app.mMuteSoundsForCutscene;
        unsigned long long interval=Sexy::gUpdateIntervalNs,phase=Sexy::gLegacyTickPhaseNs;
        int whole=Sexy::gWholeLegacyTicks;
        double ticks=Sexy::gUpdateTicks,steps=Sexy::gStepsPerLegacyTick;
        std::int64_t visual=app.mEffectSystem->mReanimationHolder->mVisualTimeNs;
        std::int64_t battle=app.mEffectSystem->mReanimationHolder->mBattleTimeNs;
        ~Restore() {
            app.mEffectSystem->EffectSystemFreeAll();
            app.mBoard=nullptr;app.mCreditScreen=nullptr;
            app.mPlayerInfo=player;app.mZenGarden=garden;app.mMusic=music;
            app.mSoundSystem=foley;app.mPoolEffect=pool;app.mGameMode=mode;app.mGameScene=scene;
            app.mApplicationTimeNs=application;app.mMuteSoundsForCutscene=mute;
            app.mFrameTiming.mIntervalNs=targetInterval;
            Sexy::gUpdateIntervalNs=interval;Sexy::gLegacyTickPhaseNs=phase;
            Sexy::gWholeLegacyTicks=whole;Sexy::gUpdateTicks=ticks;Sexy::gStepsPerLegacyTick=steps;
            app.mEffectSystem->mReanimationHolder->mVisualTimeNs=visual;
            app.mEffectSystem->mReanimationHolder->mBattleTimeNs=battle;
        }
    } restore{app};
    profile.mId=47;profile.mLevel=8;profile.mFinishedAdventure=0;
    app.mPlayerInfo=&profile;app.mZenGarden=&garden;app.mMusic=&music;
    app.mSoundSystem=&foley;app.mPoolEffect=&pool;app.mMuteSoundsForCutscene=false;
    auto& clocks=*app.mEffectSystem->mReanimationHolder;

    // The first interval crosses both night cues (7.25s and 7s remaining).
    // The second also crosses expiry; both must reach real StartBurst before
    // the warning is consumed. No mocked scheduler or copied cue predicate.
    for(const std::uint64_t step:{600'000'000ULL,7'600'000'000ULL}) {
        app.mGameMode=GAMEMODE_ADVENTURE;app.mGameScene=SCENE_PLAYING;
        clocks.mVisualTimeNs=clocks.mBattleTimeNs=0;
        music.mCurMusicTune=MUSIC_TUNE_NIGHT_MOONGRAINS;
        music.mMusicBurstState=MUSIC_BURST_OFF;music.mBurstEndTimeNs=0;
        app.mApplicationTimeNs=static_cast<std::int64_t>(step);
        {
            Board board(&app);
            board.mLevel=8;board.mBackground=BACKGROUND_2_NIGHT;
            board.mCurrentWave=1;board.mNumWaves=20;
            for(auto& wave:board.mZombiesInWave)
                for(auto& type:wave)type=ZOMBIE_INVALID;
            board.mHugeWaveCountDown=750;
            board.mNextZombieWaveTimeNs=7'500'000'000;
            board.mZombieWaveCountdownDurationNs=7'500'000'000;
            Sexy::ApplySimulationStep(step);
            board.mLevelTimeNs=step;
            board.UpdateZombieSpawning();
            require(music.mMusicBurstState==MUSIC_BURST_STARTING&&
                music.mBurstEndTimeNs==static_cast<std::int64_t>(step)+4'000'000'000,
                "Huge-wave interval discarded the night burst cue when voice or expiry also crossed");
            require(board.mCurrentWave==(step<7'500'000'000ULL?1:2),
                "Huge-wave cue processing changed the authoritative spawn deadline");
            const auto burstEnd=music.mBurstEndTimeNs;
            music.mMusicBurstState=MUSIC_BURST_OFF;
            board.UpdateZombieSpawning();
            require(music.mMusicBurstState==MUSIC_BURST_OFF&&music.mBurstEndTimeNs==burstEnd,
                "Huge-wave cue repeated without an advancing owner interval");
        }
        app.mBoard=nullptr;app.mEffectSystem->ProcessDeleteQueue();
        std::cout<<"PASS real huge-wave night cues intervalNs="<<step<<'\n';
    }

    app.mGameMode=GAMEMODE_ADVENTURE;
    app.mGameScene=SCENE_PLAYING;
    {
        Board board(&app);
        board.mLevel=35;
        board.mBackground=BACKGROUND_2_NIGHT;
        board.mNumWaves=2;
        board.mCurrentWave=0;
        for(auto& wave:board.mZombiesInWave)
            for(auto& type:wave)type=ZOMBIE_INVALID;
        board.mZombiesInWave[0][0]=ZOMBIE_NORMAL;
        board.mLevelTimeNs=8'000'000'000ULL;
        board.mNextZombieWaveTimeNs=7'500'000'000;
        board.mHugeWaveCountDown=1;
        const auto save=(std::filesystem::current_path()/"adventure-4-5-wave.dat64").string();
        require(LawnSaveGame(&board,save),"Could not write the 4-5 resume fixture");
        board.mLevel=profile.mLevel;
        require(LawnLoadGame(&board,save)&&board.mLevel==35&&profile.mLevel==8,
            "4-5 resume fixture did not restore the board independently of the profile");
        Sexy::ApplySimulationStep(10'000'000ULL);
        board.UpdateZombieSpawning();
        require(board.mCurrentWave==0&&board.mZombies.mSize==0,
            "Resumed 4-5 consumed a saved wave countdown");
        std::filesystem::remove(save);
    }
    app.mBoard=nullptr;
    app.mEffectSystem->ProcessDeleteQueue();
    std::cout<<"PASS resumed Adventure 4-5 suppresses scheduled waves\n";

    {
        Board board(&app);
        board.mLevel=8;
        board.mBackground=BACKGROUND_1_DAY;
        board.mNumWaves=20;
        constexpr int row=2;
        auto* plant=board.NewPlant(4,row,SEED_TALLNUT,SEED_NONE);
        require(plant,"Could not create the Tall-nut fixture");
        std::array<Zombie*,4> newspapers{};
        for(auto& zombie:newspapers) {
            zombie=board.AddZombieInRow(ZOMBIE_NEWSPAPER,row,0);
            require(zombie,"Could not create the Newspaper Zombie fixture");
        }
        const auto bite=[&](Zombie& zombie) { zombie.EatPlant(0,0,0,plant); };
        plant->mPlantHealth=307;
        for(auto* zombie:newspapers)
            bite(*zombie);
        require(plant->mSeedType==SEED_SQUASH&&plant->mState==STATE_NOTREADY&&
            plant->mPlantHealth==275&&!plant->mDead,
            "Stacked Newspaper bites disagreed with the original idle Squash path");
        for(auto state:{STATE_SQUASH_LOOK,STATE_SQUASH_PRE_LAUNCH}) {
            plant->mState=state;
            bite(*newspapers.back());
            require(plant->mPlantHealth==275&&!plant->mDead,
                "A Newspaper bite damaged the converted Squash after its attack had started");
        }
        plant->mState=STATE_NOTREADY;
        plant->mPlantHealth=3;
        bite(*newspapers.back());
        require(plant->mDead,"The converted idle Squash no longer uses the ordinary death check");
    }
    app.mBoard=nullptr;
    app.mEffectSystem->ProcessDeleteQueue();
    std::cout<<"PASS stacked Newspaper bites across Tall-nut conversion states\n";

    {
        Board board(&app);
        board.mLevel=8;
        board.mNumWaves=20;
        board.mBackground=BACKGROUND_1_DAY;
        constexpr int row=2;
        board.mPlantRow[row]=PLANTROW_NORMAL;
        auto* tallNut=board.NewPlant(4,row,SEED_TALLNUT,SEED_NONE);
        auto* vehicle=board.AddZombieInRow(ZOMBIE_ZAMBONI,row,0);
        require(tallNut&&vehicle,"Could not create the Tall-nut crush fixtures");
        const auto plantRect=tallNut->GetPlantRect();
        const auto attackRect=vehicle->GetZombieAttackRect();
        vehicle->mX+=plantRect.mX+plantRect.mWidth/2-attackRect.mX-attackRect.mWidth/2;
        tallNut->mPlantHealth=299;
        vehicle->CheckSquish(0,0,0,ZombieAttackType::ATTACKTYPE_DRIVE_OVER);
        require(!tallNut->mSquished&&!tallNut->mDead&&tallNut->mSeedType==SEED_TALLNUT&&
            tallNut->mPlantHealth==299,"Vehicle crushing changed the original Tall-nut immunity");
        auto* control=board.NewPlant(4,row,SEED_PEASHOOTER,SEED_NONE);
        require(control,"Could not create the vehicle crush control");
        vehicle->CheckSquish(0,0,0,ZombieAttackType::ATTACKTYPE_DRIVE_OVER);
        require(control->mSquished&&!tallNut->mSquished,
            "The vehicle fixture did not actually crush plants in the Tall-nut cell");
        tallNut->mPlantHealth=2099;
        tallNut->TakeHeavyImpactDamage(0,0,0);
        require(!tallNut->mDead&&tallNut->mSeedType==SEED_TALLNUT&&tallNut->mPlantHealth==299,
            "A heavy hit transformed a surviving Tall-nut at the bite threshold");
        tallNut->mPlantHealth=1800;
        tallNut->TakeHeavyImpactDamage(0,0,0);
        require(tallNut->mDead&&tallNut->mSeedType==SEED_TALLNUT,
            "A lethal heavy hit did not finish the Tall-nut as in original 95");
    }
    app.mBoard=nullptr;
    app.mEffectSystem->ProcessDeleteQueue();
    std::cout<<"PASS original 95 vehicle crush immunity and Tall-nut heavy hit thresholds\n";

    app.mGameMode=GAMEMODE_MINIGAME_SEEING_STARS;
    {
        Board board(&app);
        board.mLevel=8;
        board.mBackground=BACKGROUND_1_DAY;
        int targetCol=-1,targetRow=-1;
        for(int row=0;row<5&&targetCol<0;++row) {
            board.mPlantRow[row]=PLANTROW_NORMAL;
            for(int col=0;col<MAX_GRID_SIZE_X;++col)
                if(board.mChallenge->GetArtChallengeSeed(col,row)==SEED_STARFRUIT) {
                    targetCol=col;
                    targetRow=row;
                    break;
                }
        }
        require(targetCol>=0,"Seeing Stars has no target cell");
        require(board.CanPlantAt(targetCol,targetRow,SEED_GRAVEBUSTER)==PLANTING_ONLY_ON_GRAVES,
            "Seeing Stars accepted Grave Buster without a grave");
        require(board.AddGridItem(GRIDITEM_GRAVESTONE,targetCol,targetRow),
            "Could not create the Seeing Stars gravestone");
        require(board.CanPlantAt(targetCol,targetRow,SEED_GRAVEBUSTER)==PLANTING_OK,
            "Seeing Stars rejected Grave Buster on a target grave");
        auto* eater=board.NewPlant(targetCol,targetRow,SEED_GRAVEBUSTER,SEED_NONE);
        require(eater,"Could not create Grave Buster");
        eater->mState=STATE_GRAVEBUSTER_EATING;
        eater->mStateCountdown=0;
        eater->UpdateGraveBuster(0,0,0);
        require(eater->mDead&&board.mGravesCleared==1&&!board.GetGraveStoneAt(targetCol,targetRow),
            "Grave Buster did not clear the target gravestone");
        require(board.CanPlantAt(targetCol,targetRow,SEED_STARFRUIT)==PLANTING_OK&&
            board.CanPlantAt(targetCol,targetRow,SEED_PEASHOOTER)==PLANTING_NOT_ON_ART,
            "Seeing Stars did not restore its target planting rule after the grave was eaten");
    }
    app.mBoard=nullptr;
    app.mEffectSystem->ProcessDeleteQueue();
    app.mGameMode=GAMEMODE_ADVENTURE;
    std::cout<<"PASS Seeing Stars real grave eating and target planting\n";

    app.mGameScene=SCENE_CREDIT;
    clocks.mVisualTimeNs=clocks.mBattleTimeNs=0;
    {
        CreditScreen credits(&app);app.mCreditScreen=&credits;
        auto* movie=credits.PlayReanim(1);
        const auto movieId=credits.mCreditsReanimID;
        const auto frameCount=movie->mDefinition->mTracks.tracks[0].mTransforms.count-1;
        require(frameCount>336,"Credits fixture has no terminal scream-stop event");
        movie->Seek(335,frameCount);
        credits.mBlinkCountdown=INT_MAX;

        // A fake playback backend stays live until production StopFoley calls
        // Release. Its callback records which movie still owns that action.
        struct ScreamPlayback final:SoundInstance {
            CreditScreen& credits;Reanimation& movie;ReanimationID id;
            bool released=false,stoppedBeforeTransition=false;
            ScreamPlayback(CreditScreen& c,Reanimation& m,ReanimationID value)
                :credits(c),movie(m),id(value){}
            void Release() override {
                stoppedBeforeTransition=credits.mCreditsPhase==CreditsPhase::CREDITS_MAIN1&&
                    credits.mCreditsReanimID==id&&!movie.mDead;
                released=true;
            }
            void SetBaseVolume(double) override {}
            void SetBasePan(int) override {}
            void AdjustPitch(double) override {}
            void SetVolume(double) override {}
            void SetPan(int) override {}
            bool Play(bool,bool) override {return true;}
            void Stop() override {}
            bool IsPlaying() override {return !released;}
            bool IsReleased() override {return released;}
        } scream(credits,*movie,movieId);
        auto& slot=foley.mFoleyTypeData[FOLEY_SCREAM].mFoleyInstances[0];
        slot.mInstance=&scream;slot.mRefCount=1;slot.mPaused=false;
        struct ClearPlayback {
            FoleyInstance& slot;
            ~ClearPlayback(){slot.mInstance=nullptr;slot.mRefCount=0;slot.mPaused=false;}
        } clear{slot};
        Sexy::ApplySimulationStep(static_cast<std::uint64_t>(movie->mPeriodNs)+1);
        credits.UpdateMovie();
        require(scream.released&&scream.stoppedBeforeTransition&&slot.mInstance==nullptr,
            "Credits replaced its retiring movie before consuming its terminal scream-stop event");
        require(credits.mCreditsPhase==CreditsPhase::CREDITS_MAIN2&&credits.mCreditsReanimID!=movieId,
            "Credits terminal event handling prevented the normal movie transition");

        // Drive the production sync loop with a stopped, deterministic timer:
        // an app step of 100ms and a 4ms rendering target must consume the
        // missing 100ms total, not consume that whole app step 25 times.
        clocks.mVisualTimeNs=0;
        credits.PlayReanim(1);credits.mCreditsPhase=CreditsPhase::CREDITS_MAIN1;
        credits.mDrawCount=1;credits.mUpdateCount=2;credits.mPreloaded=true;credits.mDontSync=false;
        credits.mTimerSinceStart.Start();credits.mTimerSinceStart.SetStartTime(100);credits.mTimerSinceStart.Stop();
        const auto expectedNs=static_cast<std::int64_t>(credits.mTimerSinceStart.GetDuration())*1'000'000;
        app.mFrameTiming.mIntervalNs=4'000'000;
        Sexy::ApplySimulationStep(100'000'000);
        credits.Update();
        require(clocks.mVisualTimeNs==expectedNs&&Sexy::gUpdateIntervalNs==100'000'000,
            "Credits catch-up multiplied elapsed time or changed the shared app step");
        app.mCreditScreen=nullptr;
    }
    app.mEffectSystem->EffectSystemFreeAll();
    std::cout<<"PASS real Credits terminal StopFoley and bounded catch-up time budget\n";
}
