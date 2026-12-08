/*    
    This file is a part of Stonefish.

    Stonefish is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Stonefish is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

//
//  AcousticModem.h
//  Stonefish
//
//  Created by Patryk CieÃ…â€ºlak on 26/02/2020.
//  Copyright (c) 2020-2026 Patryk Cieslak. All rights reserved.
//

#pragma once

#include <map>
#include "comms/Comm.h"

namespace sf
{
    struct AcousticDataFrame : public CommDataFrame
    {
        Vector3 txPosition;
        Scalar travelled;
        Scalar propagationTime {0};
        Scalar outboundTime {0};
        bool profiled {false};
    };
    
    //! An abstract class representing an acoustic modem.
    class AcousticModem : public Comm
    {
    public:
        //! A constructor.
        /*!
         \param uniqueName a name for the comm device
         \param deviceId an identification code of the device
         \param minVerticalFOVDeg the minimum vertical angle of radiation pattern [deg]
         \param maxVerticalFOVDeg the maximum vertical angle of radiation pattern [deg]
         \param operatingRange the operating range [m]
         */
        AcousticModem(std::string_view uniqueName, uint64_t deviceId, Scalar minVerticalFOVDeg, Scalar maxVerticalFOVDeg, Scalar operatingRange);
        
        //! A destructor.
        virtual ~AcousticModem();
        
        //! A method used to send a message.
        /*!
         \param data the data to be sent
         */
        virtual void SendMessage(const std::vector<uint8_t>& data) override;
        
        //! A method that processes all messages in the rx buffer.
        virtual void ProcessMessages() override;
        
        //! A method used to update position of the modem based on measurements from USBL or another device.
        /*!
         \param pos Cartesian position [m]
         \param absolute a flag to indicate if the position is absolute
         \param referenceFrame name of the frame that the position is defined in
         */
        void UpdatePosition(Vector3 pos, bool absolute, std::string referenceFrame = std::string(""));
        
        //! A method implementing the rendering of the comm device.
        std::vector<Renderable> Render();
        
        //! A method to set if occlusion test should be enabled.
        /*!
         \param enabled a flag to indicate if the occusion test should be enabled
         */
        void SetOcclusionTest(bool enabled);

        //! A method to retrieve the position of the device in the designated reference frame.
        /*!
         \param pos a pointer to the position vector
         \param referenceFrame a pointer to the name of the reference frame
         */
        void GetPosition(Vector3& pos, std::string& referenceFrame);

        //! A method informing if occlusion testing is enabled for the modem device.
        bool GetOcclusionTest() const;
        
        //! A method returning the type of the comm.
        virtual CommType GetType() const;

        //! A method returning the construction info for the sensor.
        static ConstructInfo GetConstructInfo();

        //! A method constructing the sensor based on info structure.
        /*!
         \param info a construction info structure
        */
        static std::unique_ptr<AcousticModem> Construct(std::string_view uniqueName, uint64_t deviceId, ConstructInfo& info);
        
    protected:
        //! A method performing internal comm state update.
        /*!
         \param dt the step time of the simulation [s]
         */
        virtual void InternalUpdate(Scalar dt) override;
        
        static AcousticModem* GetNode(uint64_t deviceId);
        
    private:
        bool IsReceptionPossible(Vector3 dir, Scalar distance);
        
        std::map<std::shared_ptr<AcousticDataFrame>, Vector3> propagating_;
        Scalar range_;
        Scalar minFov2_;
        Scalar maxFov2_;
        Vector3 position_;
        std::string frame_;
        bool occlusion_;
        
        static void AddNode(AcousticModem* node);
        static void RemoveNode(uint64_t deviceId);
        static bool MutualContact(uint64_t device1Id, uint64_t device2Id);
        static std::vector<uint64_t> GetNodeIds();
        
        static std::map<uint64_t, AcousticModem*> nodes;
    };
}
