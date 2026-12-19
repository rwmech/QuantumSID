<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE eagle SYSTEM "eagle.dtd">
<eagle version="9.6.2">
 <drawing>
  <settings>
   <setting alwaysvectorfont="no"/>
   <setting verticaltext="up"/>
  </settings>
  <grid distance="0.1" unitdist="inch" unit="inch" style="lines" multiple="1" display="no" altdistance="0.01" altunitdist="inch" altunit="inch"/>
  <layers>
   <layer number="1" name="Top" color="4" fill="1" visible="yes" active="yes"/>
   <layer number="16" name="Bottom" color="1" fill="1" visible="yes" active="yes"/>
   <layer number="17" name="Pads" color="2" fill="1" visible="yes" active="yes"/>
   <layer number="18" name="Vias" color="2" fill="1" visible="yes" active="yes"/>
   <layer number="19" name="Unrouted" color="6" fill="1" visible="yes" active="yes"/>
   <layer number="20" name="Dimension" color="24" fill="1" visible="yes" active="yes"/>
   <layer number="21" name="tPlace" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="22" name="bPlace" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="23" name="tOrigins" color="15" fill="1" visible="yes" active="yes"/>
   <layer number="24" name="bOrigins" color="15" fill="1" visible="yes" active="yes"/>
   <layer number="25" name="tNames" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="26" name="bNames" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="27" name="tValues" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="28" name="bValues" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="29" name="tStop" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="30" name="bStop" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="31" name="tCream" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="32" name="bCream" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="35" name="tGlue" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="36" name="bGlue" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="39" name="tKeepout" color="4" fill="1" visible="yes" active="yes"/>
   <layer number="40" name="bKeepout" color="1" fill="1" visible="yes" active="yes"/>
   <layer number="41" name="tRestrict" color="4" fill="1" visible="yes" active="yes"/>
   <layer number="42" name="bRestrict" color="1" fill="1" visible="yes" active="yes"/>
   <layer number="43" name="vRestrict" color="2" fill="1" visible="yes" active="yes"/>
   <layer number="44" name="Drills" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="45" name="Holes" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="46" name="Milling" color="3" fill="1" visible="yes" active="yes"/>
   <layer number="47" name="Measures" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="48" name="Document" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="49" name="Reference" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="51" name="tDocu" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="52" name="bDocu" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="91" name="Nets" color="2" fill="1" visible="yes" active="yes"/>
   <layer number="92" name="Busses" color="1" fill="1" visible="yes" active="yes"/>
   <layer number="93" name="Pins" color="2" fill="1" visible="yes" active="yes"/>
   <layer number="94" name="Symbols" color="4" fill="1" visible="yes" active="yes"/>
   <layer number="95" name="Names" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="96" name="Values" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="97" name="Info" color="7" fill="1" visible="yes" active="yes"/>
   <layer number="98" name="Guide" color="6" fill="1" visible="yes" active="yes"/>
  </layers>
  <schematic xreflabel="%F%N/%S.%C%R" xrefpart="/%S.%C%R">
   <libraries>
    <library name="quantumsid">
     <description>QuantumSID v0.1 parts (generated)</description>
     <packages>
      <package name="ZERO_SOCKET">
       <description>RP2350-Zero on female headers (Waveshare outline)</description>
       <pad name="5V" x="-7.62" y="10.16" drill="1" diameter="1.8" shape="square"/>
       <pad name="GND" x="-7.62" y="7.62" drill="1" diameter="1.8" shape="round"/>
       <pad name="3V3" x="-7.62" y="5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP29" x="-7.62" y="2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP28" x="-7.62" y="0" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP27" x="-7.62" y="-2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP26" x="-7.62" y="-5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP15" x="-7.62" y="-7.62" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP14" x="-7.62" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP0" x="7.62" y="10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP1" x="7.62" y="7.62" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP2" x="7.62" y="5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP3" x="7.62" y="2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP4" x="7.62" y="0" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP5" x="7.62" y="-2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP6" x="7.62" y="-5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP7" x="7.62" y="-7.62" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP8" x="7.62" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP13" x="-5.08" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP12" x="-2.54" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP11" x="0" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP10" x="2.54" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <pad name="GP9" x="5.08" y="-10.16" drill="1" diameter="1.8" shape="round"/>
       <wire x1="-9" y1="-11.75" x2="9" y2="-11.75" width="0.1" layer="51"/>
       <wire x1="9" y1="-11.75" x2="9" y2="11.75" width="0.1" layer="51"/>
       <wire x1="9" y1="11.75" x2="-9" y2="11.75" width="0.1" layer="51"/>
       <wire x1="-9" y1="11.75" x2="-9" y2="-11.75" width="0.1" layer="51"/>
       <wire x1="-4" y1="6.5" x2="4.33" y2="6.5" width="0.1" layer="51"/>
       <wire x1="4.33" y1="6.5" x2="4.33" y2="11.75" width="0.1" layer="51"/>
       <wire x1="4.33" y1="11.75" x2="-4" y2="11.75" width="0.1" layer="51"/>
       <wire x1="-4" y1="11.75" x2="-4" y2="6.5" width="0.1" layer="51"/>
       <wire x1="-8.89" y1="-11.43" x2="-6.35" y2="-11.43" width="0.15" layer="21"/>
       <wire x1="-6.35" y1="-11.43" x2="-6.35" y2="11.43" width="0.15" layer="21"/>
       <wire x1="-6.35" y1="11.43" x2="-8.89" y2="11.43" width="0.15" layer="21"/>
       <wire x1="-8.89" y1="11.43" x2="-8.89" y2="-11.43" width="0.15" layer="21"/>
       <wire x1="6.35" y1="-11.43" x2="8.89" y2="-11.43" width="0.15" layer="21"/>
       <wire x1="8.89" y1="-11.43" x2="8.89" y2="11.43" width="0.15" layer="21"/>
       <wire x1="8.89" y1="11.43" x2="6.35" y2="11.43" width="0.15" layer="21"/>
       <wire x1="6.35" y1="11.43" x2="6.35" y2="-11.43" width="0.15" layer="21"/>
       <wire x1="-6.35" y1="-11.43" x2="6.35" y2="-11.43" width="0.15" layer="21"/>
       <wire x1="6.35" y1="-11.43" x2="6.35" y2="-8.89" width="0.15" layer="21"/>
       <wire x1="6.35" y1="-8.89" x2="-6.35" y2="-8.89" width="0.15" layer="21"/>
       <wire x1="-6.35" y1="-8.89" x2="-6.35" y2="-11.43" width="0.15" layer="21"/>
       <text x="-1.5" y="12.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-13.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="R0603">
       <description>0603 chip</description>
       <smd name="1" x="-0.825" y="0" dx="0.8" dy="0.95" layer="1" roundness="25"/>
       <smd name="2" x="0.825" y="0" dx="0.8" dy="0.95" layer="1" roundness="25"/>
       <wire x1="-0.8" y1="-0.4" x2="0.8" y2="-0.4" width="0.1" layer="51"/>
       <wire x1="0.8" y1="-0.4" x2="0.8" y2="0.4" width="0.1" layer="51"/>
       <wire x1="0.8" y1="0.4" x2="-0.8" y2="0.4" width="0.1" layer="51"/>
       <wire x1="-0.8" y1="0.4" x2="-0.8" y2="-0.4" width="0.1" layer="51"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="SOD123">
       <description>SOD-123 diode</description>
       <smd name="C" x="-1.65" y="0" dx="0.9" dy="1.2" layer="1" roundness="25"/>
       <smd name="A" x="1.65" y="0" dx="0.9" dy="1.2" layer="1" roundness="25"/>
       <wire x1="-1.4" y1="-0.8" x2="1.4" y2="-0.8" width="0.1" layer="51"/>
       <wire x1="1.4" y1="-0.8" x2="1.4" y2="0.8" width="0.1" layer="51"/>
       <wire x1="1.4" y1="0.8" x2="-1.4" y2="0.8" width="0.1" layer="51"/>
       <wire x1="-1.4" y1="0.8" x2="-1.4" y2="-0.8" width="0.1" layer="51"/>
       <wire x1="-0.9" y1="0.95" x2="0.9" y2="0.95" width="0.15" layer="21"/>
       <wire x1="-0.9" y1="-0.95" x2="0.9" y2="-0.95" width="0.15" layer="21"/>
       <wire x1="-0.6" y1="0.95" x2="-0.6" y2="-0.95" width="0.3" layer="21"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="JST_SH4_RA">
       <description>JST SH 4-pin SM04B-SRSS-TB (Qwiic/STEMMA QT)</description>
       <smd name="1" x="-1.5" y="2" dx="0.6" dy="1.55" layer="1" roundness="25"/>
       <smd name="2" x="-0.5" y="2" dx="0.6" dy="1.55" layer="1" roundness="25"/>
       <smd name="3" x="0.5" y="2" dx="0.6" dy="1.55" layer="1" roundness="25"/>
       <smd name="4" x="1.5" y="2" dx="0.6" dy="1.55" layer="1" roundness="25"/>
       <smd name="MP1" x="-2.8" y="-1.875" dx="1.2" dy="1.8" layer="1" roundness="20"/>
       <smd name="MP2" x="2.8" y="-1.875" dx="1.2" dy="1.8" layer="1" roundness="20"/>
       <wire x1="-3" y1="-2.575" x2="3" y2="-2.575" width="0.1" layer="51"/>
       <wire x1="3" y1="-2.575" x2="3" y2="1.675" width="0.1" layer="51"/>
       <wire x1="3" y1="1.675" x2="-3" y2="1.675" width="0.1" layer="51"/>
       <wire x1="-3" y1="1.675" x2="-3" y2="-2.575" width="0.1" layer="51"/>
       <wire x1="-2" y1="-2.7" x2="2" y2="-2.7" width="0.15" layer="21"/>
       <wire x1="-2.2" y1="1.1" x2="-2.2" y2="0.4" width="0.15" layer="21"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="HDR_1X7">
       <description>1x7 2.54 mm header</description>
       <pad name="1" x="0" y="0" drill="1" diameter="1.7" shape="square"/>
       <pad name="2" x="2.54" y="0" drill="1" diameter="1.7" shape="round"/>
       <pad name="3" x="5.08" y="0" drill="1" diameter="1.7" shape="round"/>
       <pad name="4" x="7.62" y="0" drill="1" diameter="1.7" shape="round"/>
       <pad name="5" x="10.16" y="0" drill="1" diameter="1.7" shape="round"/>
       <pad name="6" x="12.7" y="0" drill="1" diameter="1.7" shape="round"/>
       <pad name="7" x="15.24" y="0" drill="1" diameter="1.7" shape="round"/>
       <wire x1="-1.27" y1="-1.27" x2="16.51" y2="-1.27" width="0.15" layer="21"/>
       <wire x1="16.51" y1="-1.27" x2="16.51" y2="1.27" width="0.15" layer="21"/>
       <wire x1="16.51" y1="1.27" x2="-1.27" y2="1.27" width="0.15" layer="21"/>
       <wire x1="-1.27" y1="1.27" x2="-1.27" y2="-1.27" width="0.15" layer="21"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="SJ2">
       <description>2-pad solder jumper, open</description>
       <smd name="1" x="-0.55" y="0" dx="0.8" dy="1.2" layer="1" cream="no"/>
       <smd name="2" x="0.55" y="0" dx="0.8" dy="1.2" layer="1" cream="no"/>
       <wire x1="-1.2" y1="-0.9" x2="1.2" y2="-0.9" width="0.12" layer="21"/>
       <wire x1="1.2" y1="-0.9" x2="1.2" y2="0.9" width="0.12" layer="21"/>
       <wire x1="1.2" y1="0.9" x2="-1.2" y2="0.9" width="0.12" layer="21"/>
       <wire x1="-1.2" y1="0.9" x2="-1.2" y2="-0.9" width="0.12" layer="21"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
      <package name="AMP_BRK_1X7">
       <description>MAX98357A I2S amp breakout on 1x7 socket</description>
       <pad name="LRC" x="0" y="7.62" drill="1" diameter="1.8" shape="square"/>
       <pad name="BCLK" x="0" y="5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="DIN" x="0" y="2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GAIN" x="0" y="0" drill="1" diameter="1.8" shape="round"/>
       <pad name="SD" x="0" y="-2.54" drill="1" diameter="1.8" shape="round"/>
       <pad name="GND" x="0" y="-5.08" drill="1" diameter="1.8" shape="round"/>
       <pad name="VIN" x="0" y="-7.62" drill="1" diameter="1.8" shape="round"/>
       <wire x1="-1.27" y1="-8.89" x2="1.27" y2="-8.89" width="0.15" layer="21"/>
       <wire x1="1.27" y1="-8.89" x2="1.27" y2="8.89" width="0.15" layer="21"/>
       <wire x1="1.27" y1="8.89" x2="-1.27" y2="8.89" width="0.15" layer="21"/>
       <wire x1="-1.27" y1="8.89" x2="-1.27" y2="-8.89" width="0.15" layer="21"/>
       <wire x1="-1.27" y1="-8.9" x2="18.13" y2="-8.9" width="0.1" layer="51"/>
       <wire x1="18.13" y1="-8.9" x2="18.13" y2="8.9" width="0.1" layer="51"/>
       <wire x1="18.13" y1="8.9" x2="-1.27" y2="8.9" width="0.1" layer="51"/>
       <wire x1="-1.27" y1="8.9" x2="-1.27" y2="-8.9" width="0.1" layer="51"/>
       <wire x1="14" y1="-3" x2="18.13" y2="-3" width="0.1" layer="51"/>
       <wire x1="14" y1="3" x2="18.13" y2="3" width="0.1" layer="51"/>
       <text x="-1.5" y="2.5" size="0.8" layer="25">&gt;NAME</text>
       <text x="-1.5" y="-3.2" size="0.6" layer="27">&gt;VALUE</text>
      </package>
     </packages>
     <symbols>
      <symbol name="RP2350-ZERO">
       <wire x1="-7.62" y1="-21.59" x2="7.62" y2="-21.59" width="0.254" layer="94"/>
       <wire x1="7.62" y1="-21.59" x2="7.62" y2="21.59" width="0.254" layer="94"/>
       <wire x1="7.62" y1="21.59" x2="-7.62" y2="21.59" width="0.254" layer="94"/>
       <wire x1="-7.62" y1="21.59" x2="-7.62" y2="-21.59" width="0.254" layer="94"/>
       <pin name="5V" x="-12.7" y="19.05" length="middle" direction="pwr" rot="R0"/>
       <pin name="3V3" x="-12.7" y="16.51" length="middle" direction="pwr" rot="R0"/>
       <pin name="GND" x="-12.7" y="13.97" length="middle" direction="pwr" rot="R0"/>
       <pin name="GP26" x="-12.7" y="11.43" length="middle" direction="pas" rot="R0"/>
       <pin name="GP27" x="-12.7" y="8.89" length="middle" direction="pas" rot="R0"/>
       <pin name="GP28" x="-12.7" y="6.35" length="middle" direction="pas" rot="R0"/>
       <pin name="GP29" x="-12.7" y="3.81" length="middle" direction="pas" rot="R0"/>
       <pin name="GP4" x="12.7" y="19.05" length="middle" direction="pas" rot="R180"/>
       <pin name="GP5" x="12.7" y="16.51" length="middle" direction="pas" rot="R180"/>
       <pin name="GP0" x="12.7" y="13.97" length="middle" direction="pas" rot="R180"/>
       <pin name="GP1" x="12.7" y="11.43" length="middle" direction="pas" rot="R180"/>
       <pin name="GP2" x="12.7" y="8.89" length="middle" direction="pas" rot="R180"/>
       <pin name="GP3" x="12.7" y="6.35" length="middle" direction="pas" rot="R180"/>
       <pin name="GP9" x="12.7" y="3.81" length="middle" direction="pas" rot="R180"/>
       <pin name="GP10" x="12.7" y="1.27" length="middle" direction="pas" rot="R180"/>
       <pin name="GP11" x="12.7" y="-1.27" length="middle" direction="pas" rot="R180"/>
       <pin name="GP6" x="12.7" y="-3.81" length="middle" direction="pas" rot="R180"/>
       <pin name="GP7" x="12.7" y="-6.35" length="middle" direction="pas" rot="R180"/>
       <pin name="GP8" x="12.7" y="-8.89" length="middle" direction="pas" rot="R180"/>
       <pin name="GP12" x="12.7" y="-11.43" length="middle" direction="pas" rot="R180"/>
       <pin name="GP13" x="12.7" y="-13.97" length="middle" direction="pas" rot="R180"/>
       <pin name="GP14" x="12.7" y="-16.51" length="middle" direction="pas" rot="R180"/>
       <pin name="GP15" x="12.7" y="-19.05" length="middle" direction="pas" rot="R180"/>
       <text x="-7.62" y="22.39" size="1.778" layer="95">&gt;NAME</text>
       <text x="-7.62" y="-24.19" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="MAX98357_BRK">
       <wire x1="-7.62" y1="-10.16" x2="7.62" y2="-10.16" width="0.254" layer="94"/>
       <wire x1="7.62" y1="-10.16" x2="7.62" y2="10.16" width="0.254" layer="94"/>
       <wire x1="7.62" y1="10.16" x2="-7.62" y2="10.16" width="0.254" layer="94"/>
       <wire x1="-7.62" y1="10.16" x2="-7.62" y2="-10.16" width="0.254" layer="94"/>
       <pin name="BCLK" x="-12.7" y="7.62" length="middle" direction="pas" rot="R0"/>
       <pin name="LRC" x="-12.7" y="5.08" length="middle" direction="pas" rot="R0"/>
       <pin name="DIN" x="-12.7" y="2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="SD" x="-12.7" y="0" length="middle" direction="pas" rot="R0"/>
       <pin name="GAIN" x="-12.7" y="-2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="VIN" x="-12.7" y="-5.08" length="middle" direction="pwr" rot="R0"/>
       <pin name="GND" x="-12.7" y="-7.62" length="middle" direction="pwr" rot="R0"/>
       <text x="-7.62" y="10.96" size="1.778" layer="95">&gt;NAME</text>
       <text x="-7.62" y="-12.76" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="R">
       <wire x1="-2.54" y1="-1.27" x2="2.54" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="-1.27" x2="2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="1.27" x2="-2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="-2.54" y1="1.27" x2="-2.54" y2="-1.27" width="0.254" layer="94"/>
       <pin name="1" x="-5.08" y="0" length="short" direction="pas" rot="R0" visible="off"/>
       <pin name="2" x="5.08" y="0" length="short" direction="pas" rot="R180" visible="off"/>
       <text x="-2.54" y="2.07" size="1.778" layer="95">&gt;NAME</text>
       <text x="-2.54" y="-3.87" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="SCHOTTKY">
       <wire x1="-2.54" y1="-1.27" x2="2.54" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="-1.27" x2="2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="1.27" x2="-2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="-2.54" y1="1.27" x2="-2.54" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="0.6" y1="-1.27" x2="0.6" y2="1.27" width="0.4064" layer="94"/>
       <pin name="A" x="-5.08" y="0" length="short" direction="pas" rot="R0" visible="off"/>
       <pin name="C" x="5.08" y="0" length="short" direction="pas" rot="R180" visible="off"/>
       <text x="-2.54" y="2.07" size="1.778" layer="95">&gt;NAME</text>
       <text x="-2.54" y="-3.87" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="QWIIC">
       <wire x1="-7.62" y1="-5.08" x2="7.62" y2="-5.08" width="0.254" layer="94"/>
       <wire x1="7.62" y1="-5.08" x2="7.62" y2="5.08" width="0.254" layer="94"/>
       <wire x1="7.62" y1="5.08" x2="-7.62" y2="5.08" width="0.254" layer="94"/>
       <wire x1="-7.62" y1="5.08" x2="-7.62" y2="-5.08" width="0.254" layer="94"/>
       <pin name="3V3" x="-12.7" y="2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="SDA" x="-12.7" y="0" length="middle" direction="pas" rot="R0"/>
       <pin name="SCL" x="-12.7" y="-2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="GND" x="12.7" y="2.54" length="middle" direction="pas" rot="R180"/>
       <pin name="SHIELD" x="12.7" y="0" length="middle" direction="pas" rot="R180"/>
       <text x="-7.62" y="5.88" size="1.778" layer="95">&gt;NAME</text>
       <text x="-7.62" y="-7.68" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="HOST_HDR">
       <wire x1="-7.62" y1="-7.62" x2="7.62" y2="-7.62" width="0.254" layer="94"/>
       <wire x1="7.62" y1="-7.62" x2="7.62" y2="7.62" width="0.254" layer="94"/>
       <wire x1="7.62" y1="7.62" x2="-7.62" y2="7.62" width="0.254" layer="94"/>
       <wire x1="-7.62" y1="7.62" x2="-7.62" y2="-7.62" width="0.254" layer="94"/>
       <pin name="SDA" x="-12.7" y="5.08" length="middle" direction="pas" rot="R0"/>
       <pin name="SCL" x="-12.7" y="2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="TX" x="-12.7" y="0" length="middle" direction="pas" rot="R0"/>
       <pin name="RX" x="-12.7" y="-2.54" length="middle" direction="pas" rot="R0"/>
       <pin name="BUSY" x="-12.7" y="-5.08" length="middle" direction="pas" rot="R0"/>
       <pin name="5V" x="12.7" y="5.08" length="middle" direction="pas" rot="R180"/>
       <pin name="GND" x="12.7" y="2.54" length="middle" direction="pas" rot="R180"/>
       <text x="-7.62" y="8.42" size="1.778" layer="95">&gt;NAME</text>
       <text x="-7.62" y="-10.22" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="SOLDERJUMPER">
       <wire x1="-2.54" y1="-1.27" x2="2.54" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="-1.27" x2="2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="2.54" y1="1.27" x2="-2.54" y2="1.27" width="0.254" layer="94"/>
       <wire x1="-2.54" y1="1.27" x2="-2.54" y2="-1.27" width="0.254" layer="94"/>
       <pin name="1" x="-5.08" y="0" length="short" direction="pas" rot="R0" visible="off"/>
       <pin name="2" x="5.08" y="0" length="short" direction="pas" rot="R180" visible="off"/>
       <text x="-2.54" y="2.07" size="1.778" layer="95">&gt;NAME</text>
       <text x="-2.54" y="-3.87" size="1.778" layer="96">&gt;VALUE</text>
      </symbol>
      <symbol name="SUP_GND">
       <wire x1="0" y1="0" x2="0" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="-1.27" y1="-1.27" x2="1.27" y2="-1.27" width="0.254" layer="94"/>
       <wire x1="-0.762" y1="-1.778" x2="0.762" y2="-1.778" width="0.254" layer="94"/>
       <wire x1="-0.254" y1="-2.286" x2="0.254" y2="-2.286" width="0.254" layer="94"/>
       <text x="-1.905" y="-4.064" size="1.27" layer="96">&gt;VALUE</text>
       <pin name="GND" x="0" y="0" visible="off" length="point" direction="sup" rot="R0"/>
      </symbol>
      <symbol name="SUP_P5V">
       <wire x1="0" y1="0" x2="0" y2="1.27" width="0.254" layer="94"/>
       <wire x1="-1.27" y1="1.27" x2="1.27" y2="1.27" width="0.254" layer="94"/>
       <text x="-1.905" y="1.778" size="1.27" layer="96">&gt;VALUE</text>
       <pin name="+5V" x="0" y="0" visible="off" length="point" direction="sup" rot="R0"/>
      </symbol>
      <symbol name="SUP_P3V3">
       <wire x1="0" y1="0" x2="0" y2="1.27" width="0.254" layer="94"/>
       <wire x1="-1.27" y1="1.27" x2="1.27" y2="1.27" width="0.254" layer="94"/>
       <text x="-1.905" y="1.778" size="1.27" layer="96">&gt;VALUE</text>
       <pin name="+3V3" x="0" y="0" visible="off" length="point" direction="sup" rot="R0"/>
      </symbol>
     </symbols>
     <devicesets>
      <deviceset name="RP2350-ZERO" prefix="U" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="RP2350-ZERO" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="ZERO_SOCKET">
         <connects>
          <connect gate="G$1" pin="5V" pad="5V"/>
          <connect gate="G$1" pin="3V3" pad="3V3"/>
          <connect gate="G$1" pin="GND" pad="GND"/>
          <connect gate="G$1" pin="GP26" pad="GP26"/>
          <connect gate="G$1" pin="GP27" pad="GP27"/>
          <connect gate="G$1" pin="GP28" pad="GP28"/>
          <connect gate="G$1" pin="GP29" pad="GP29"/>
          <connect gate="G$1" pin="GP4" pad="GP4"/>
          <connect gate="G$1" pin="GP5" pad="GP5"/>
          <connect gate="G$1" pin="GP0" pad="GP0"/>
          <connect gate="G$1" pin="GP1" pad="GP1"/>
          <connect gate="G$1" pin="GP2" pad="GP2"/>
          <connect gate="G$1" pin="GP3" pad="GP3"/>
          <connect gate="G$1" pin="GP9" pad="GP9"/>
          <connect gate="G$1" pin="GP10" pad="GP10"/>
          <connect gate="G$1" pin="GP11" pad="GP11"/>
          <connect gate="G$1" pin="GP6" pad="GP6"/>
          <connect gate="G$1" pin="GP7" pad="GP7"/>
          <connect gate="G$1" pin="GP8" pad="GP8"/>
          <connect gate="G$1" pin="GP12" pad="GP12"/>
          <connect gate="G$1" pin="GP13" pad="GP13"/>
          <connect gate="G$1" pin="GP14" pad="GP14"/>
          <connect gate="G$1" pin="GP15" pad="GP15"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="MAX98357_BRK" prefix="U" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="MAX98357_BRK" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="AMP_BRK_1X7">
         <connects>
          <connect gate="G$1" pin="LRC" pad="LRC"/>
          <connect gate="G$1" pin="BCLK" pad="BCLK"/>
          <connect gate="G$1" pin="DIN" pad="DIN"/>
          <connect gate="G$1" pin="GAIN" pad="GAIN"/>
          <connect gate="G$1" pin="SD" pad="SD"/>
          <connect gate="G$1" pin="GND" pad="GND"/>
          <connect gate="G$1" pin="VIN" pad="VIN"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="R" prefix="R" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="R" x="0" y="0"/>
       </gates>
       <devices>
        <device name="0603" package="R0603">
         <connects>
          <connect gate="G$1" pin="1" pad="1"/>
          <connect gate="G$1" pin="2" pad="2"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="SCHOTTKY" prefix="D" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="SCHOTTKY" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="SOD123">
         <connects>
          <connect gate="G$1" pin="A" pad="A"/>
          <connect gate="G$1" pin="C" pad="C"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="QWIIC" prefix="J" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="QWIIC" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="JST_SH4_RA">
         <connects>
          <connect gate="G$1" pin="GND" pad="1"/>
          <connect gate="G$1" pin="3V3" pad="2"/>
          <connect gate="G$1" pin="SDA" pad="3"/>
          <connect gate="G$1" pin="SCL" pad="4"/>
          <connect gate="G$1" pin="SHIELD" pad="MP1 MP2"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="HOST_HDR" prefix="J" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="HOST_HDR" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="HDR_1X7">
         <connects>
          <connect gate="G$1" pin="5V" pad="1"/>
          <connect gate="G$1" pin="GND" pad="2"/>
          <connect gate="G$1" pin="TX" pad="3"/>
          <connect gate="G$1" pin="RX" pad="4"/>
          <connect gate="G$1" pin="SDA" pad="5"/>
          <connect gate="G$1" pin="SCL" pad="6"/>
          <connect gate="G$1" pin="BUSY" pad="7"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="SOLDERJUMPER" prefix="SJ" uservalue="yes">
       <gates>
        <gate name="G$1" symbol="SOLDERJUMPER" x="0" y="0"/>
       </gates>
       <devices>
        <device name="" package="SJ2">
         <connects>
          <connect gate="G$1" pin="1" pad="1"/>
          <connect gate="G$1" pin="2" pad="2"/>
         </connects>
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="GND" prefix="SUPPLY">
       <gates>
        <gate name="G$1" symbol="SUP_GND" x="0" y="0"/>
       </gates>
       <devices>
        <device name="">
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="+5V" prefix="SUPPLY">
       <gates>
        <gate name="G$1" symbol="SUP_P5V" x="0" y="0"/>
       </gates>
       <devices>
        <device name="">
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
      <deviceset name="+3V3" prefix="SUPPLY">
       <gates>
        <gate name="G$1" symbol="SUP_P3V3" x="0" y="0"/>
       </gates>
       <devices>
        <device name="">
         <technologies>
          <technology name=""/>
         </technologies>
        </device>
       </devices>
      </deviceset>
     </devicesets>
    </library>
   </libraries>
   <attributes/>
   <variantdefs/>
   <classes>
    <class number="0" name="default" width="0" drill="0"/>
    <class number="1" name="power" width="0.5" drill="0"/>
   </classes>
   <parts>
    <part name="U1" library="quantumsid" deviceset="RP2350-ZERO" device="" value="RP2350-Zero"/>
    <part name="U2" library="quantumsid" deviceset="MAX98357_BRK" device="" value="MAX98357A breakout"/>
    <part name="D1" library="quantumsid" deviceset="SCHOTTKY" device="" value="B5819W">
     <attribute name="LCSC" value="C8598"/>
    </part>
    <part name="R2" library="quantumsid" deviceset="R" device="0603" value="4.7k">
     <attribute name="LCSC" value="C23162"/>
    </part>
    <part name="R3" library="quantumsid" deviceset="R" device="0603" value="4.7k">
     <attribute name="LCSC" value="C23162"/>
    </part>
    <part name="SJ1" library="quantumsid" deviceset="SOLDERJUMPER" device="" value="QWIIC_3V3"/>
    <part name="J1" library="quantumsid" deviceset="QWIIC" device="" value="QWIIC">
     <attribute name="LCSC" value="C160404"/>
    </part>
    <part name="J2" library="quantumsid" deviceset="HOST_HDR" device="" value="HOST"/>
    <part name="SUPPLY1" library="quantumsid" deviceset="GND" device="" value="GND"/>
    <part name="SUPPLY2" library="quantumsid" deviceset="GND" device="" value="GND"/>
    <part name="SUPPLY3" library="quantumsid" deviceset="GND" device="" value="GND"/>
    <part name="SUPPLY4" library="quantumsid" deviceset="GND" device="" value="GND"/>
    <part name="SUPPLY5" library="quantumsid" deviceset="+5V" device="" value="+5V"/>
    <part name="SUPPLY6" library="quantumsid" deviceset="+5V" device="" value="+5V"/>
    <part name="SUPPLY7" library="quantumsid" deviceset="+5V" device="" value="+5V"/>
    <part name="SUPPLY8" library="quantumsid" deviceset="+3V3" device="" value="+3V3"/>
    <part name="SUPPLY9" library="quantumsid" deviceset="+3V3" device="" value="+3V3"/>
   </parts>
   <sheets>
    <sheet>
     <plain>
      <text x="-30.48" y="50.8" size="3.81" layer="97">QuantumSID v0.1 (prototype)</text>
      <text x="63.5" y="24.384" size="1.27" layer="97">Host link: I2C, UART, BUSY</text>
      <text x="20.32" y="6.604" size="1.27" layer="97">I2S to amp</text>
      <text x="74.93" y="1.27" size="1.27" layer="97">U2 is the MAX98357A breakout in a socket: it carries its own</text>
      <text x="74.93" y="-1.524" size="1.27" layer="97">bypass caps, SD 1M (mono L+R) and speaker terminal.</text>
      <text x="74.93" y="-4.318" size="1.27" layer="97">GAIN and SD left open: 9 dB, mono.</text>
      <text x="30.48" y="43.18" size="1.27" layer="97">SJ1 open: Qwiic 3V3 not tied to the Zero 3V3</text>
      <text x="91.44" y="27.94" size="1.27" layer="97">D1 stops host 5V back-feeding USB</text>
     </plain>
     <instances>
      <instance part="U1" gate="G$1" x="0" y="1.27" rot="R0"/>
      <instance part="U2" gate="G$1" x="60.96" y="-2.54" rot="R0"/>
      <instance part="D1" gate="G$1" x="109.22" y="20.32" rot="R0"/>
      <instance part="R2" gate="G$1" x="25.4" y="27.94" rot="R270"/>
      <instance part="R3" gate="G$1" x="30.48" y="27.94" rot="R270"/>
      <instance part="SJ1" gate="G$1" x="40.64" y="35.56" rot="R0"/>
      <instance part="J1" gate="G$1" x="60.96" y="33.02" rot="R0"/>
      <instance part="J2" gate="G$1" x="86.36" y="15.24" rot="R0"/>
      <instance part="SUPPLY1" gate="G$1" x="-20.32" y="15.24"/>
      <instance part="SUPPLY2" gate="G$1" x="48.26" y="-15.24"/>
      <instance part="SUPPLY3" gate="G$1" x="78.74" y="30.48"/>
      <instance part="SUPPLY4" gate="G$1" x="104.14" y="15.24"/>
      <instance part="SUPPLY5" gate="G$1" x="-20.32" y="20.32"/>
      <instance part="SUPPLY6" gate="G$1" x="40.64" y="-7.62"/>
      <instance part="SUPPLY7" gate="G$1" x="119.38" y="20.32"/>
      <instance part="SUPPLY8" gate="G$1" x="-25.4" y="17.78"/>
      <instance part="SUPPLY9" gate="G$1" x="25.4" y="35.56"/>
     </instances>
     <busses/>
     <nets>
      <net name="GND" class="1">
       <segment>
        <pinref part="U1" gate="G$1" pin="GND"/>
        <pinref part="SUPPLY1" gate="G$1" pin="GND"/>
        <wire x1="-12.7" y1="15.24" x2="-20.32" y2="15.24" width="0.1524" layer="91"/>
       </segment>
       <segment>
        <pinref part="U2" gate="G$1" pin="GND"/>
        <pinref part="SUPPLY2" gate="G$1" pin="GND"/>
        <wire x1="48.26" y1="-10.16" x2="48.26" y2="-15.24" width="0.1524" layer="91"/>
       </segment>
       <segment>
        <pinref part="J1" gate="G$1" pin="GND"/>
        <pinref part="J1" gate="G$1" pin="SHIELD"/>
        <pinref part="SUPPLY3" gate="G$1" pin="GND"/>
        <wire x1="73.66" y1="35.56" x2="78.74" y2="35.56" width="0.1524" layer="91"/>
        <wire x1="78.74" y1="35.56" x2="78.74" y2="33.02" width="0.1524" layer="91"/>
        <wire x1="73.66" y1="33.02" x2="78.74" y2="33.02" width="0.1524" layer="91"/>
        <wire x1="78.74" y1="33.02" x2="78.74" y2="30.48" width="0.1524" layer="91"/>
        <junction x="78.74" y="33.02"/>
       </segment>
       <segment>
        <pinref part="J2" gate="G$1" pin="GND"/>
        <pinref part="SUPPLY4" gate="G$1" pin="GND"/>
        <wire x1="99.06" y1="17.78" x2="104.14" y2="17.78" width="0.1524" layer="91"/>
        <wire x1="104.14" y1="17.78" x2="104.14" y2="15.24" width="0.1524" layer="91"/>
       </segment>
      </net>
      <net name="+5V" class="1">
       <segment>
        <pinref part="U1" gate="G$1" pin="5V"/>
        <pinref part="SUPPLY5" gate="G$1" pin="+5V"/>
        <wire x1="-12.7" y1="20.32" x2="-20.32" y2="20.32" width="0.1524" layer="91"/>
       </segment>
       <segment>
        <pinref part="U2" gate="G$1" pin="VIN"/>
        <pinref part="SUPPLY6" gate="G$1" pin="+5V"/>
        <wire x1="48.26" y1="-7.62" x2="40.64" y2="-7.62" width="0.1524" layer="91"/>
       </segment>
       <segment>
        <pinref part="D1" gate="G$1" pin="C"/>
        <pinref part="SUPPLY7" gate="G$1" pin="+5V"/>
        <wire x1="114.3" y1="20.32" x2="119.38" y2="20.32" width="0.1524" layer="91"/>
       </segment>
      </net>
      <net name="VHOST" class="1">
       <segment>
        <pinref part="J2" gate="G$1" pin="5V"/>
        <pinref part="D1" gate="G$1" pin="A"/>
        <wire x1="99.06" y1="20.32" x2="104.14" y2="20.32" width="0.1524" layer="91"/>
        <label x="99.568" y="21.228" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="+3V3" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="3V3"/>
        <pinref part="SUPPLY8" gate="G$1" pin="+3V3"/>
        <wire x1="-12.7" y1="17.78" x2="-25.4" y2="17.78" width="0.1524" layer="91"/>
       </segment>
       <segment>
        <pinref part="R2" gate="G$1" pin="1"/>
        <pinref part="R3" gate="G$1" pin="1"/>
        <pinref part="SJ1" gate="G$1" pin="1"/>
        <pinref part="SUPPLY9" gate="G$1" pin="+3V3"/>
        <wire x1="25.4" y1="33.02" x2="30.48" y2="33.02" width="0.1524" layer="91"/>
        <wire x1="30.48" y1="33.02" x2="35.56" y2="33.02" width="0.1524" layer="91"/>
        <wire x1="35.56" y1="33.02" x2="35.56" y2="35.56" width="0.1524" layer="91"/>
        <wire x1="25.4" y1="33.02" x2="25.4" y2="35.56" width="0.1524" layer="91"/>
        <junction x="25.4" y="33.02"/>
        <junction x="30.48" y="33.02"/>
       </segment>
      </net>
      <net name="QWIIC_3V3" class="0">
       <segment>
        <pinref part="SJ1" gate="G$1" pin="2"/>
        <pinref part="J1" gate="G$1" pin="3V3"/>
        <wire x1="45.72" y1="35.56" x2="48.26" y2="35.56" width="0.1524" layer="91"/>
       </segment>
      </net>
      <net name="SDA" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP4"/>
        <pinref part="R2" gate="G$1" pin="2"/>
        <pinref part="J1" gate="G$1" pin="SDA"/>
        <pinref part="J2" gate="G$1" pin="SDA"/>
        <wire x1="12.7" y1="20.32" x2="25.4" y2="20.32" width="0.1524" layer="91"/>
        <wire x1="25.4" y1="20.32" x2="40.64" y2="20.32" width="0.1524" layer="91"/>
        <wire x1="40.64" y1="20.32" x2="73.66" y2="20.32" width="0.1524" layer="91"/>
        <wire x1="25.4" y1="20.32" x2="25.4" y2="22.86" width="0.1524" layer="91"/>
        <wire x1="40.64" y1="20.32" x2="40.64" y2="33.02" width="0.1524" layer="91"/>
        <wire x1="40.64" y1="33.02" x2="48.26" y2="33.02" width="0.1524" layer="91"/>
        <junction x="25.4" y="20.32"/>
        <junction x="40.64" y="20.32"/>
        <label x="53.34" y="20.72" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="SCL" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP5"/>
        <pinref part="R3" gate="G$1" pin="2"/>
        <pinref part="J1" gate="G$1" pin="SCL"/>
        <pinref part="J2" gate="G$1" pin="SCL"/>
        <wire x1="12.7" y1="17.78" x2="30.48" y2="17.78" width="0.1524" layer="91"/>
        <wire x1="30.48" y1="17.78" x2="43.18" y2="17.78" width="0.1524" layer="91"/>
        <wire x1="43.18" y1="17.78" x2="73.66" y2="17.78" width="0.1524" layer="91"/>
        <wire x1="30.48" y1="17.78" x2="30.48" y2="22.86" width="0.1524" layer="91"/>
        <wire x1="43.18" y1="17.78" x2="43.18" y2="30.48" width="0.1524" layer="91"/>
        <wire x1="43.18" y1="30.48" x2="48.26" y2="30.48" width="0.1524" layer="91"/>
        <junction x="30.48" y="17.78"/>
        <junction x="43.18" y="17.78"/>
        <label x="53.34" y="18.18" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="TX" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP0"/>
        <pinref part="J2" gate="G$1" pin="TX"/>
        <wire x1="12.7" y1="15.24" x2="73.66" y2="15.24" width="0.1524" layer="91"/>
        <label x="53.34" y="15.64" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="RX" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP1"/>
        <pinref part="J2" gate="G$1" pin="RX"/>
        <wire x1="12.7" y1="12.7" x2="73.66" y2="12.7" width="0.1524" layer="91"/>
        <label x="53.34" y="13.1" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="BUSY" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP2"/>
        <pinref part="J2" gate="G$1" pin="BUSY"/>
        <wire x1="12.7" y1="10.16" x2="73.66" y2="10.16" width="0.1524" layer="91"/>
        <label x="53.34" y="10.56" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="I2S_BCLK" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP9"/>
        <pinref part="U2" gate="G$1" pin="BCLK"/>
        <wire x1="12.7" y1="5.08" x2="48.26" y2="5.08" width="0.1524" layer="91"/>
        <label x="27.94" y="5.48" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="I2S_LRCLK" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP10"/>
        <pinref part="U2" gate="G$1" pin="LRC"/>
        <wire x1="12.7" y1="2.54" x2="48.26" y2="2.54" width="0.1524" layer="91"/>
        <label x="27.94" y="2.94" size="1.27" layer="95"/>
       </segment>
      </net>
      <net name="I2S_DIN" class="0">
       <segment>
        <pinref part="U1" gate="G$1" pin="GP11"/>
        <pinref part="U2" gate="G$1" pin="DIN"/>
        <wire x1="12.7" y1="0" x2="48.26" y2="0" width="0.1524" layer="91"/>
        <label x="27.94" y="0.4" size="1.27" layer="95"/>
       </segment>
      </net>
     </nets>
    </sheet>
   </sheets>
  </schematic>
 </drawing>
</eagle>
