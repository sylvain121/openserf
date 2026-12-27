/*
 * test_serf_direction.cc - Tests for Serf::direction_set
 *
 * Copyright (C) 2026
 *
 * This file is part of freeserf.
 *
 * freeserf is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * freeserf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with freeserf.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include "src/data.h"
#include "src/serf.h"

TEST(SerfDirection, KnightThresholds) {
  const Serf::Type knights[] = {
    Serf::TypeKnight0, Serf::TypeKnight1, Serf::TypeKnight2,
    Serf::TypeKnight3, Serf::TypeKnight4
  };
  for (Serf::Type t : knights) {
    EXPECT_EQ(Data::SerfDirectionKnightWalk,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0x00));
    EXPECT_EQ(Data::SerfDirectionKnightWalk,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0x7f));
    EXPECT_EQ(Data::SerfDirectionKnightFight,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0x80));
    EXPECT_EQ(Data::SerfDirectionKnightFight,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0xbf));
    EXPECT_EQ(Data::SerfDirectionKnightVictory,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0xc0));
    EXPECT_EQ(Data::SerfDirectionKnightVictory,
              Serf::direction_set(t, Serf::StateIdleInStock, 0, 0xff));
  }
}

TEST(SerfDirection, Dead) {
  EXPECT_EQ(Data::SerfDirectionKnightDead,
            Serf::direction_set(Serf::TypeDead, Serf::StateNull, 0, 0x00));
  EXPECT_EQ(Data::SerfDirectionKnightDead,
            Serf::direction_set(Serf::TypeDead, Serf::StateNull, 0, 0xff));
}

TEST(SerfDirection, SailorBoatStates) {
  EXPECT_EQ(Data::SerfDirectionBoat,
            Serf::direction_set(Serf::TypeSailor, Serf::StateTransporting,
                                0, 0));
  EXPECT_EQ(Data::SerfDirectionBoat,
            Serf::direction_set(Serf::TypeSailor, Serf::StateTransporting,
                                5, 0));
  EXPECT_EQ(Data::SerfDirectionBoat,
            Serf::direction_set(Serf::TypeSailor, Serf::StateLostSailor,
                                0, 0));
  EXPECT_EQ(Data::SerfDirectionBoat,
            Serf::direction_set(Serf::TypeSailor, Serf::StateFreeSailing,
                                0, 0));
}

TEST(SerfDirection, SailorOnFootStatesUseWalk) {
  EXPECT_EQ(Data::SerfDirectionWalk,
            Serf::direction_set(Serf::TypeSailor, Serf::StateIdleInStock,
                                0, 0));
  EXPECT_EQ(Data::SerfDirectionWalk,
            Serf::direction_set(Serf::TypeSailor, Serf::StateReadyToEnter,
                                0, 0));
  EXPECT_EQ(Data::SerfDirectionWalk,
            Serf::direction_set(Serf::TypeSailor, Serf::StateEnteringBuilding,
                                0, 0));
}

TEST(SerfDirection, CarrierWithCargoUsesWalk) {
  const Serf::Type carriers[] = {
    Serf::TypeTransporter, Serf::TypeGeneric, Serf::TypeTransporterInventory
  };
  const Serf::State states[] = {
    Serf::StateTransporting, Serf::StateDelivering,
    Serf::StateEnteringBuilding, Serf::StateWaitForResourceOut
  };
  for (Serf::Type t : carriers) {
    for (Serf::State s : states) {
      EXPECT_EQ(Data::SerfDirectionWalk,
                Serf::direction_set(t, s, 5, 0))
          << "carrier=" << static_cast<int>(t)
          << " state=" << static_cast<int>(s);
    }
  }
}

TEST(SerfDirection, CarrierDeliveryZeroUsesDefaultMapping) {
  EXPECT_EQ(Data::SerfDirectionWalk,
            Serf::direction_set(Serf::TypeTransporter,
                                Serf::StateIdleInStock, 0, 0));
  EXPECT_EQ(Data::SerfDirectionWalk,
            Serf::direction_set(Serf::TypeTransporter,
                                Serf::StateTransporting, 0, 0));
}

TEST(SerfDirection, NonCarrierWithDeliveryUsesWorkMapping) {
  EXPECT_EQ(Data::SerfDirectionHammer,
            Serf::direction_set(Serf::TypeBuilder, Serf::StateBuilding,
                                5, 0));
}

TEST(SerfDirection, WorkMapping) {
  const Serf::State hammer[] = {
    Serf::StateBuilding, Serf::StateBuildingCastle, Serf::StateSmelting,
    Serf::StateMakingWeapon, Serf::StateMakingTool,
    Serf::StateBuildingBoat, Serf::StateSamplingGeoSpot
  };
  for (Serf::State s : hammer) {
    EXPECT_EQ(Data::SerfDirectionHammer,
              Serf::direction_set(Serf::TypeBuilder, s, 0, 0));
  }

  EXPECT_EQ(Data::SerfDirectionShovel,
            Serf::direction_set(Serf::TypeDigger, Serf::StateDigging, 0, 0));

  EXPECT_EQ(Data::SerfDirectionAxe,
            Serf::direction_set(Serf::TypeLumberjack, Serf::StateLogging,
                                0, 0));
  EXPECT_EQ(Data::SerfDirectionAxe,
            Serf::direction_set(Serf::TypeSawmiller, Serf::StateSawing,
                                0, 0));

  EXPECT_EQ(Data::SerfDirectionPick,
            Serf::direction_set(Serf::TypeStonecutter,
                                Serf::StateStoneCutting, 0, 0));
  EXPECT_EQ(Data::SerfDirectionPick,
            Serf::direction_set(Serf::TypeMiner, Serf::StateMining, 0, 0));

  const Serf::State hoe[] = {
    Serf::StateFarming, Serf::StatePlanting, Serf::StatePigFarming,
    Serf::StateButchering, Serf::StateMilling, Serf::StateBaking
  };
  for (Serf::State s : hoe) {
    EXPECT_EQ(Data::SerfDirectionHoe,
              Serf::direction_set(Serf::TypeFarmer, s, 0, 0));
  }

  EXPECT_EQ(Data::SerfDirectionRod,
            Serf::direction_set(Serf::TypeFisher, Serf::StateFishing, 0, 0));
}

TEST(SerfDirection, IdleAndFreeStatesUseWalk) {
  const Serf::State states[] = {
    Serf::StateIdleInStock, Serf::StateIdleOnPath, Serf::StateWaitIdleOnPath,
    Serf::StateWakeAtFlag, Serf::StateWakeOnPath, Serf::StateReadyToEnter,
    Serf::StateReadyToLeave, Serf::StateReadyToLeaveInventory,
    Serf::StateFinishedBuilding, Serf::StateDefendingHut,
    Serf::StateDefendingTower, Serf::StateDefendingFortress,
    Serf::StateDefendingCastle, Serf::StateFreeWalking,
    Serf::StatePlanningLogging
  };
  for (Serf::State s : states) {
    EXPECT_EQ(Data::SerfDirectionWalk,
              Serf::direction_set(Serf::TypeGeneric, s, 0, 0))
        << "state=" << static_cast<int>(s);
  }
}
