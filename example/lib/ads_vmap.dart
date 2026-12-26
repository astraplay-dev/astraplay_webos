// The ads of `ads_page.dart`. Your app gets this from its ad server.

// Public test streams. All answered on 2026-12-23.

/// Google's sample video for testing ads: 60 s. In both files the index (`moov`)
/// comes before the pictures, checked with range requests. A player of a file with
/// the index at its end needs more requests before it can start, and one such file
/// did not load within the host's limit in a simulator.
const String longAdUrl =
    'https://storage.googleapis.com/gvabox/media/samples/stock.mp4';

/// A flower, from the sample files of MDN (CC0): 5 s.
const String shortAdUrl =
    'https://interactive-examples.mdn.mozilla.net/media/cc0-videos/flower.mp4';

/// The .invalid domain never resolves, so this must fail.
const String deadAdUrl = 'https://ads.invalid/missing.mp4';

/// Two ads before the video, of which the first can be skipped after 5 s; one ad
/// at 0:30; one that cannot load at 1:00; and one after the video.
///
/// The beacon URLs lead nowhere. The page only logs them.
const String adsVmap =
    '''
<vmap:VMAP xmlns:vmap="http://www.iab.net/videosuite/vmap" version="1.0">
  <vmap:AdBreak timeOffset="start" breakType="linear" breakId="pre">
    <vmap:AdSource>
      <vmap:VASTAdData>
        <VAST version="4.2">
          <Ad id="long" sequence="1"><InLine>
            <AdSystem>Example</AdSystem>
            <AdTitle>long</AdTitle>
            <Impression>https://ads.invalid/impression?ad=long</Impression>
            <Error><![CDATA[https://ads.invalid/error?ad=long&code=[ERRORCODE]]]></Error>
            <Creatives><Creative><Linear skipoffset="00:00:05">
              <Duration>00:01:00</Duration>
              <TrackingEvents>
                <Tracking event="start">https://ads.invalid/start?ad=long</Tracking>
                <Tracking event="pause">https://ads.invalid/pause?ad=long</Tracking>
                <Tracking event="resume">https://ads.invalid/resume?ad=long</Tracking>
                <Tracking event="skip">https://ads.invalid/skip?ad=long</Tracking>
                <Tracking event="complete">https://ads.invalid/complete?ad=long</Tracking>
              </TrackingEvents>
              <MediaFiles>
                <MediaFile delivery="progressive" type="video/mp4" width="960" height="540">$longAdUrl</MediaFile>
              </MediaFiles>
            </Linear></Creative></Creatives>
          </InLine></Ad>
          <Ad id="short" sequence="2"><InLine>
            <AdSystem>Example</AdSystem>
            <AdTitle>short</AdTitle>
            <Impression>https://ads.invalid/impression?ad=short</Impression>
            <Error><![CDATA[https://ads.invalid/error?ad=short&code=[ERRORCODE]]]></Error>
            <Creatives><Creative><Linear>
              <Duration>00:00:05</Duration>
              <TrackingEvents>
                <Tracking event="start">https://ads.invalid/start?ad=short</Tracking>
                <Tracking event="pause">https://ads.invalid/pause?ad=short</Tracking>
                <Tracking event="resume">https://ads.invalid/resume?ad=short</Tracking>
                <Tracking event="complete">https://ads.invalid/complete?ad=short</Tracking>
              </TrackingEvents>
              <MediaFiles>
                <MediaFile delivery="progressive" type="video/mp4" width="960" height="540">$shortAdUrl</MediaFile>
              </MediaFiles>
            </Linear></Creative></Creatives>
          </InLine></Ad>
        </VAST>
      </vmap:VASTAdData>
    </vmap:AdSource>
    <vmap:TrackingEvents>
      <vmap:Tracking event="breakStart">https://ads.invalid/break-start?id=pre</vmap:Tracking>
      <vmap:Tracking event="breakEnd">https://ads.invalid/break-end?id=pre</vmap:Tracking>
    </vmap:TrackingEvents>
  </vmap:AdBreak>
  <vmap:AdBreak timeOffset="00:00:30" breakType="linear" breakId="mid">
    <vmap:AdSource>
      <vmap:VASTAdData>
        <VAST version="4.2">
          <Ad id="mid"><InLine>
            <AdSystem>Example</AdSystem>
            <AdTitle>mid</AdTitle>
            <Impression>https://ads.invalid/impression?ad=mid</Impression>
            <Error><![CDATA[https://ads.invalid/error?ad=mid&code=[ERRORCODE]]]></Error>
            <Creatives><Creative><Linear>
              <Duration>00:00:05</Duration>
              <TrackingEvents>
                <Tracking event="start">https://ads.invalid/start?ad=mid</Tracking>
                <Tracking event="pause">https://ads.invalid/pause?ad=mid</Tracking>
                <Tracking event="resume">https://ads.invalid/resume?ad=mid</Tracking>
                <Tracking event="complete">https://ads.invalid/complete?ad=mid</Tracking>
              </TrackingEvents>
              <MediaFiles>
                <MediaFile delivery="progressive" type="video/mp4" width="960" height="540">$shortAdUrl</MediaFile>
              </MediaFiles>
            </Linear></Creative></Creatives>
          </InLine></Ad>
        </VAST>
      </vmap:VASTAdData>
    </vmap:AdSource>
    <vmap:TrackingEvents>
      <vmap:Tracking event="breakStart">https://ads.invalid/break-start?id=mid</vmap:Tracking>
      <vmap:Tracking event="breakEnd">https://ads.invalid/break-end?id=mid</vmap:Tracking>
    </vmap:TrackingEvents>
  </vmap:AdBreak>
  <vmap:AdBreak timeOffset="00:01:00" breakType="linear" breakId="dead">
    <vmap:AdSource>
      <vmap:VASTAdData>
        <VAST version="4.2">
          <Ad id="dead"><InLine>
            <AdSystem>Example</AdSystem>
            <AdTitle>dead</AdTitle>
            <Impression>https://ads.invalid/impression?ad=dead</Impression>
            <Error><![CDATA[https://ads.invalid/error?ad=dead&code=[ERRORCODE]]]></Error>
            <Creatives><Creative><Linear>
              <Duration>00:00:05</Duration>
              <TrackingEvents>
                <Tracking event="start">https://ads.invalid/start?ad=dead</Tracking>
                <Tracking event="pause">https://ads.invalid/pause?ad=dead</Tracking>
                <Tracking event="resume">https://ads.invalid/resume?ad=dead</Tracking>
                <Tracking event="complete">https://ads.invalid/complete?ad=dead</Tracking>
              </TrackingEvents>
              <MediaFiles>
                <MediaFile delivery="progressive" type="video/mp4" width="960" height="540">$deadAdUrl</MediaFile>
              </MediaFiles>
            </Linear></Creative></Creatives>
          </InLine></Ad>
        </VAST>
      </vmap:VASTAdData>
    </vmap:AdSource>
    <vmap:TrackingEvents>
      <vmap:Tracking event="breakStart">https://ads.invalid/break-start?id=dead</vmap:Tracking>
      <vmap:Tracking event="breakEnd">https://ads.invalid/break-end?id=dead</vmap:Tracking>
    </vmap:TrackingEvents>
  </vmap:AdBreak>
  <vmap:AdBreak timeOffset="end" breakType="linear" breakId="post">
    <vmap:AdSource>
      <vmap:VASTAdData>
        <VAST version="4.2">
          <Ad id="post"><InLine>
            <AdSystem>Example</AdSystem>
            <AdTitle>post</AdTitle>
            <Impression>https://ads.invalid/impression?ad=post</Impression>
            <Error><![CDATA[https://ads.invalid/error?ad=post&code=[ERRORCODE]]]></Error>
            <Creatives><Creative><Linear>
              <Duration>00:00:05</Duration>
              <TrackingEvents>
                <Tracking event="start">https://ads.invalid/start?ad=post</Tracking>
                <Tracking event="pause">https://ads.invalid/pause?ad=post</Tracking>
                <Tracking event="resume">https://ads.invalid/resume?ad=post</Tracking>
                <Tracking event="complete">https://ads.invalid/complete?ad=post</Tracking>
              </TrackingEvents>
              <MediaFiles>
                <MediaFile delivery="progressive" type="video/mp4" width="960" height="540">$shortAdUrl</MediaFile>
              </MediaFiles>
            </Linear></Creative></Creatives>
          </InLine></Ad>
        </VAST>
      </vmap:VASTAdData>
    </vmap:AdSource>
    <vmap:TrackingEvents>
      <vmap:Tracking event="breakStart">https://ads.invalid/break-start?id=post</vmap:Tracking>
      <vmap:Tracking event="breakEnd">https://ads.invalid/break-end?id=post</vmap:Tracking>
    </vmap:TrackingEvents>
  </vmap:AdBreak>
</vmap:VMAP>
''';
