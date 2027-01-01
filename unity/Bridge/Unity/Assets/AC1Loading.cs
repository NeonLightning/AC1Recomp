using UnityEngine;

// The native side owns the loading window. The pixels are a second check
// so we never paint over a briefing, an FMV or the first world frame.
public sealed class AC1Loading
{
    readonly Material map;
    readonly bool original=System.Environment.GetEnvironmentVariable("AC1_TITLE")=="armored-core";
    readonly bool project=System.Environment.GetEnvironmentVariable("AC1_TITLE")=="project-phantasma";
    readonly bool master=System.Environment.GetEnvironmentVariable("AC1_TITLE")=="master-of-arena";
    string openingTitle => master ? "MoA" : project ? "PP" : "AC1";
    // AC1 garage event 5 is neither campaign request 5 nor the qualifier.
    // Mirrors AcPreload::garageTestDestination in ac_preload_signals.hpp.
    const int GarageTest=63;
    bool campaign, masterRails;
    // The opening is a presentation-only replacement. A real mission
    // visit, including its acknowledgements, always has its own lifetime.
    public bool Opening { get; private set; }
    double openingDeadline;
    bool openingCard, openingPainted;
    public string StartupLabel => project ? "PROJECT PHANTASMA   /   LOADING" :
                                  master ? "MASTER OF ARENA   /   LOADING" : "AC1   /   LOADING";
    public void BeginOpening() {
        openingDeadline=0;
        openingCard=openingPainted=false;
        // Both AC1 revisions use the same title ID. A direct state load
        // bypasses the opening on every disc, including slot zero.
        Opening=(original || project || master) &&
            string.IsNullOrEmpty(System.Environment.GetEnvironmentVariable("PSX_LOAD_SLOT"));
        if (Opening) Debug.Log(openingTitle+" opening begin");
    }

    void EndOpening(string reason) {
        Opening=false;
        Debug.Log(openingTitle+" opening end\n"+openingTitle+" opening handoff "+reason);
    }

    // The first packet can be a completely black movie frame. An explicit
    // movie format is authoritative even when the blank-device test failed.
    // The return value controls acceptance of this same bank, without a wait.
    public bool UpdateOpening(Texture2D texture,bool fresh,bool allow,
                              bool movie=false,bool presentable=true) {
        if (!Opening) return presentable;
        if (fresh && movie) {
            EndOpening("movie");
            return true;
        }
        if (!allow) {
            EndOpening("interrupted");
            return presentable;
        }
        double now=Time.realtimeSinceStartupAsDouble;
        if (openingDeadline!=0 && now>=openingDeadline) {
            EndOpening("timeout");
            return presentable;
        }
        if (!fresh) return presentable;
        if (openingDeadline==0) openingDeadline=now+11.0;
        // An unpresentable device-clear bank must not drop the custom card
        // and reveal the generic fallback before the first valid picture.
        if (!presentable) return false;
        if (texture.width==AC1Session.Width && texture.height==AC1Session.Height) {
            var pixels=texture.GetRawTextureData<Color32>();
            // Exclude the status overlay. Preserve blank pulses between the
            // two halves of the amber caption, never a logo or a prompt.
            if (!Band(pixels,21,111,939,492,5)) return true;
            if (!Band(pixels,21,111,939,195,5) && !Band(pixels,21,345,939,492,5) &&
                !Band(pixels,21,201,135,339,5) && !Band(pixels,825,201,939,339,5) &&
                Band(pixels,183,207,405,339,4,true) && Band(pixels,555,207,777,339,4,true)) {
                if (!openingCard) Debug.Log(openingTitle+" opening caption");
                openingCard=true;
                return true;
            }
        }
        EndOpening("picture");
        return true;
    }

    uint visit, showing;
    uint hintVisit;
    bool hintVisible, hintFinished;
    double lastCaption, hintDeadline;
    string deploymentBadge;
    bool shown, finished, masking, letters;
    int blankFrames;
    string destination, badge, counter, percent;
    int total, count, moduleTotal, moduleCount;
    string moduleCounter, modulePercent, buildTime;
    double buildStart;
    int buildSeconds;
    bool ready, fallback, building, briefing;
    public bool Visible { get; private set; }

    public AC1Loading() {
        var shader=Resources.Load<Shader>("AC1Terrain");
        if (shader && shader.isSupported) map=new Material(shader);
    }

    enum Frame { Other, Black, Loading }
    // Project Phantasma has two different cards. The campaign has three
    // left-aligned headings with a clear field to their right. AC Test and
    // Arena have a pulsing central caption. Ignore the top-right diagnostic
    // overlay and require blank margins so a prompt or HUD cannot qualify.
    static bool Band(Unity.Collections.NativeArray<Color32> pixels,
                     int x0,int y0,int x1,int y1,int needed,bool amber=false) {
        for (int y=y0;y<=y1;y+=6) {
            for (int x=x0;x<=x1;x+=6) {
                Color32 c=pixels[y*960+x];
                // The bank is BGRA. Color32.b reads the red byte.
                if (amber ? c.b<24 || c.b<c.g || c.g<c.r || c.b<=c.r+7 :
                            c.b<24 && c.g<24 && c.r<24) continue;
                if (--needed==0) return true;
            }
        }
        return false;
    }

    Frame ProjectFrame(Unity.Collections.NativeArray<Color32> pixels,bool reverse) {
        int threshold=Visible || masking ? 8 : 40;
        if (campaign && !reverse) {
            if (Band(pixels,495,201,777,345,6) || Band(pixels,159,441,795,495,6))
                return Frame.Other;
            if (Band(pixels,141,75,387,105,threshold,true) &&
                Band(pixels,141,201,297,225,threshold,true) &&
                Band(pixels,141,327,363,357,threshold,true)) return Frame.Loading;
            // PP draws the three mission headings in order. A confirmed
            // campaign read and the first wide heading can precede the rest.
            // Keep the top-right diagnostics outside the blank-field checks.
            int half=Visible || masking ? 16 : 48;
            if (count>0 && !fallback &&
                Band(pixels,141,75,261,105,half,true) &&
                Band(pixels,267,75,387,105,half,true) &&
                !Band(pixels,75,15,555,57,6) &&
                !Band(pixels,105,183,585,195,6) &&
                !Band(pixels,105,303,585,315,6)) return Frame.Loading;
        } else {
            if (Band(pixels,135,195,819,207,6) || Band(pixels,135,345,819,399,6) ||
                Band(pixels,21,201,93,327,6) || Band(pixels,867,201,939,327,6))
                return Frame.Other;
            if (Band(pixels,183,225,405,315,threshold,true) &&
                Band(pixels,555,225,777,315,threshold,true)) return Frame.Loading;
        }
        // Stay up through a black pulse only after a real caption.
        return Visible && !Band(pixels,87,69,861,417,6) ? Frame.Black : Frame.Other;
    }

    Frame Detect(Texture2D texture,bool reverse=false) {
        if (texture.width!=AC1Session.Width || texture.height!=AC1Session.Height)
            return Frame.Other;
        // Sample the CPU copy before upload. BGRA bytes make Color32.b
        // the red channel. The lettering spans both sides of the centre.
        var pixels=texture.GetRawTextureData<Color32>();
        if (project) return ProjectFrame(pixels,reverse);
        // Master Disc 1 requests 1–19 draw three amber rails. Two dark
        // rows reject busy frames. A blank fade alone never qualifies.
        if (masterRails && !reverse) {
            if (!masking && (visit==0 || count<=0)) return Frame.Other;
            if (Band(pixels,99,201,99,363,24,true) &&
                Band(pixels,861,201,861,363,24,true) &&
                Band(pixels,111,379,849,379,108,true) &&
                !Band(pixels,111,355,849,355,6) &&
                !Band(pixels,111,407,849,407,6)) return Frame.Loading;
            return Frame.Other;
        }
        int lit=0, left=0, right=0, outside=0;
        for (int y=3;y<540;y+=6) {
            for (int x=3;x<960;x+=6) {
                Color32 c=pixels[y*960+x];
                if (c.b<16 && c.g<16 && c.r<16) continue;
                if (y<208 || y>332 || x<120 || x>840) {
                    if (++outside>5) return Frame.Other;
                    continue;
                }
                lit++;
                if (c.b>=c.g && c.g>=c.r && c.b>c.r+7) {
                    if (x<410) left++;
                    if (x>550) right++;
                }
            }
        }
        if (lit<6) return Frame.Black;
        // The two halves of the original AC1 caption pulse. Require a
        // strong match on entry, tolerate dim lettering only on hold.
        // The outside-band content veto above always takes precedence.
        if (lit>45 && left>5 && right>5) return Frame.Loading;
        if ((letters && Visible || masking) && left>=2 && right>=2) return Frame.Loading;
        return Frame.Other;
    }

    // Return IDs use only the low 16 bits. US 1.1 deployments carry
    // MS, a nonzero sequence and one of the 47 known AC1 request IDs.
    bool ValidDeployment(uint id) {
        uint request=id&63u;
        return original && (id>>16)==0x4d53u && (id&0xffc0u)!=0 &&
               request>=1 && request<=50 && request!=16 && request!=29 && request!=39;
    }

    void EndHint() {
        if (hintVisible) Debug.Log(deploymentBadge==null ? $"AC1 return {hintVisit} end" :
                                   $"AC1 loading {hintVisit} end display-only");
        hintFinished=true;
        hintVisible=Visible=letters=false;
    }

    // Both hints cover only the stock caption. Neither can claim progress,
    // wait on native work, or publish a completion acknowledgement.
    void UpdateHint(uint id,Texture2D texture,bool fresh) {
        double now=Time.realtimeSinceStartupAsDouble;
        if (hintVisit!=id) {
            hintVisit=id;
            hintFinished=false;
            deploymentBadge=id>65535 ? "REQUEST  "+(id&63u).ToString("D2") : null;
            hintDeadline=now+(deploymentBadge==null ? 11.0 : 60.0);
            letters=false;
        }
        if (hintFinished) return;
        if (now>=hintDeadline) { EndHint(); return; }
        if (fresh) {
            Frame frame=Detect(texture,true);
            if (frame==Frame.Loading) {
                if (!hintVisible) Debug.Log(deploymentBadge==null ? $"AC1 return {id} begin" :
                    $"AC1 loading {id} begin {deploymentBadge} MISSION display-only");
                hintVisible=Visible=letters=true;
                lastCaption=now;
            } else if (hintVisible && frame==Frame.Other) {
                EndHint();
            } else if (hintVisible && now-lastCaption>.35) {
                // Let an extended black fade through. A later strong caption
                // can still match this id. A stale bank is never a new fade.
                hintVisible=Visible=letters=false;
            }
        }
    }

    public bool Update(AC1Session session,Texture2D texture,bool fresh,bool allow) {
        bool previous=Visible;
        uint hintId=0;
        ulong word=map && allow ? session.ReadLoading(out hintId) : 0;
        if (hintId>65535 && !ValidDeployment(hintId)) hintId=0;
        uint next=(uint)(word>>32);
        // A visit can start between the opening check and this channel read.
        // Never draw the startup title instead of the visit acknowledgement.
        if (Opening && (next!=0 || hintId!=0)) EndOpening("visit");
        bool wasHint=hintVisible;
        if (hintVisible && (hintId!=hintVisit || next!=0)) EndHint();
        if (next!=visit) {
            // A delayed frame from the old bank can still contain the
            // original lettering. Clear only that frame at handoff.
            masking=Visible && allow && next==0;
            Visible=finished=shown=letters=false;
            blankFrames=0;
            building=false;
            visit=next;
            if (visit!=0) {
                int request=(int)((word>>22)&63);
                briefing=(word&(1ul<<30))!=0;
                // Keep the last classifier for the delayed bank at handoff.
                masterRails=master && !briefing && request>=1 && request<20;
                if (project || master) {
                    // These are display IDs. Arena includes map selections,
                    // so the number is not necessarily the opponent's rank.
                    campaign=request>=1 && request<=(master ? 20 : 17);
                    bool arena=request>=21 && request<=(master ? 32 : 50);
                    finished=briefing || !(request==0 || campaign || arena);
                    badge=request==0 ? "GARAGE" : arena ? "ARENA" : "REQUEST  "+request.ToString("D2");
                    destination=request==0 ? "A.C. TEST" : arena ? "BATTLE" : "MISSION";
                } else if (request==GarageTest) {
                    finished=briefing;
                    badge="GARAGE";
                    destination="A.C. TEST";
                } else {
                    badge=request==0 ? "NEW GAME" : "REQUEST  "+request.ToString("D2");
                    destination=briefing ? "BRIEFING" : request==0 ? "QUALIFIER" : "MISSION";
                }
                total=(int)(word&2047);
                count=-1;
                moduleTotal=moduleCount=0;
            }
        }
        if (!allow) masking=false;
        if (masking && fresh) masking=Detect(texture)==Frame.Loading;
        if (hintId!=0 && visit==0 && showing==0 && !masking) {
            UpdateHint(hintId,texture,fresh);
            return previous || Visible;
        }
        if (visit!=0 && total>0 && !finished) {
            ready=(word&(1ul<<28))!=0;
            fallback=(word&(1ul<<29))!=0;
            bool wasBuilding=building;
            building=(word&(1ul<<31))!=0;
            if (building) {
                // Keep compiler status separate from map progress. A busy
                // worker may have no measured pair count to publish yet.
                double now=Time.realtimeSinceStartupAsDouble;
                if (!wasBuilding) { buildStart=now; buildSeconds=-1; }
                int seconds=Mathf.Max(0,(int)(now-buildStart));
                if (seconds!=buildSeconds) {
                    buildSeconds=seconds;
                    buildTime=(seconds/60).ToString("D2")+":"+(seconds%60).ToString("D2");
                }
            }
            uint modules=building ? session.LoadingModules(visit) : 0;
            int requested=(int)(modules&65535);
            int complete=Mathf.Min((int)(modules>>16),requested);
            // A sample without a matching module report can occur while
            // the native worker publishes the two words. Keep the last
            // reading during the same compile, never across visits.
            if (building && wasBuilding && requested==moduleTotal)
                complete=Mathf.Max(moduleCount,complete);
            if ((!building || !wasBuilding || requested!=0) &&
                (requested!=moduleTotal || complete!=moduleCount)) {
                moduleTotal=requested;
                moduleCount=complete;
                if (requested!=0) {
                    moduleCounter=complete+"  /  "+requested;
                    modulePercent=(complete*100/requested)+"%";
                }
            }
            int n=Mathf.Min((int)((word>>11)&2047),total);
            if (n>count) {
                count=n;
                counter=count+"  /  "+total;
                percent=(count*100/total)+"%";
            }
            if (fresh) {
                Frame frame=Detect(texture);
                blankFrames=frame==Frame.Black ? Mathf.Min(2,blankFrames+1) : 0;
                // The reader starts before the pilot briefing. A black
                // fade alone can happen repeatedly while the briefing is
                // still interactive. Require a real map read or the
                // original loading caption before taking over that fade.
                if (frame==Frame.Loading) Visible=letters=true;
                else if (!project && !briefing && count>0 && blankFrames==2) Visible=true;
                else if (frame==Frame.Other && Visible) {
                    Visible=shown=false;
                    finished=letters;
                }
            }
            if (Visible && !shown) {
                if (session.ShowLoading(visit)) {
                    showing=visit;
                    shown=true;
                    Debug.Log($"AC1 loading {visit} begin {badge} {destination} sectors={total}");
                } else Visible=false;
            }
        }
        if (previous && !wasHint && !Visible)
            Debug.Log($"AC1 loading {showing} end reads={count}/{total} ready={ready} direct={fallback}");
        return previous || Visible || masking;
    }

    public bool Present(AC1Session session,RenderTexture source,RenderTexture destinationTexture) {
        if (Opening || Visible) {
            if (map) Graphics.Blit(source,destinationTexture,map);
            else Graphics.Blit(Texture2D.blackTexture,destinationTexture);
            return true;
        }
        if (masking) Graphics.Blit(Texture2D.blackTexture,destinationTexture);
        // No custom frame can be emitted after this acknowledgement.
        if (showing!=0) {
            session.ShowLoading(0);
            showing=0;
        }
        return masking;
    }

    static readonly Color amber=new Color32(255,174,76,255);
    static readonly Color white=new Color32(246,237,224,255);
    static readonly Color hint=new Color32(192,208,215,255);
    static readonly Color mint=new Color32(130,232,190,255);
    static readonly Color dim=new Color32(104,134,146,112);
    GUIStyle label;
    float scale;
    void Text(string value,float x,float y,float size,Color color,bool bold=false,bool right=false) {
        label.fontStyle=bold ? FontStyle.Bold : FontStyle.Normal;
        label.fontSize=Mathf.Max(9,Mathf.RoundToInt(size*scale));
        label.normal.textColor=color;
        label.alignment=right ? TextAnchor.MiddleRight : TextAnchor.MiddleLeft;
        float w=Screen.width*.68f,h=label.fontSize*1.55f;
        GUI.Label(new Rect(Mathf.Round(right ? x-w : x),Mathf.Round(y-h*.5f),w,h),value,label);
    }
    static void Box(float x,float y,float w,float h,Color color) {
        GUI.color=color;
        GUI.DrawTexture(new Rect(Mathf.Round(x),Mathf.Round(y),Mathf.Max(1,Mathf.Round(w)),Mathf.Max(1,Mathf.Round(h))),Texture2D.whiteTexture);
        GUI.color=Color.white;
    }
    public void Draw(Font font,AC1Session session) {
        if (Event.current.type!=EventType.Repaint) return;
        if (label==null) label=new GUIStyle(GUI.skin.label) {
            font=font, padding=new RectOffset(), margin=new RectOffset(), wordWrap=false, richText=false
        };
        var old=GUI.color;
        GUI.color=Color.white;
        float w=Screen.width,h=Screen.height,x=w*.054f,end=w-x;
        float s=scale=Mathf.Min(w/960,h/540);
        var matrix=GUI.matrix;
        GUIUtility.RotateAroundPivot(23,new Vector2(x+14*s,.083f*h));
        for (int j=0;j<3;j++) Box(x+9*j*s,.083f*h-(8+3*j)*s,6*s,16*s,amber);
        GUI.matrix=matrix;
        Text("AC1RECOMP",x+36*s,.083f*h,15,white,true);
        Text(Opening ? "SYSTEM  STARTUP" : master ? "MASTER OF ARENA" : project ? "PROJECT PHANTASMA" : "MISSION  SYSTEM",
             end,.083f*h,11,hint,false,true);
        Box(x,h*.126f,end-x,s,dim);
        Box(x,h*.284f,26*s,2*s,amber);
        if (Opening) {
            Text(original ? "RAVENS' NEST" : "ARMORED CORE",x+35*s,h*.284f,14,amber,true);
            Text(original ? "ARMORED" : master ? "MASTER OF" : "PROJECT",x-2*s,h*.369f,56,white,true);
            Text(original ? "CORE" : master ? "ARENA" : "PHANTASMA",x-2*s,h*.471f,56,white,true);
            Box(x,h*.858f-3*s,6*s,6*s,amber);
            Text("LOADING",x+14*s,h*.858f,12,hint,true);
            Box(x,h*.902f,end-x,2*s,dim);
            GUI.color=old;
            if (!openingPainted) {
                openingPainted=true;
                Debug.Log(openingTitle+" opening repaint "+(map ? "terrain" : "plain"));
            }
            return;
        }
        if (hintVisible) {
            Text(deploymentBadge ?? "MISSION  SYSTEM",x+35*s,h*.284f,14,amber,true);
            Text(deploymentBadge==null ? "RETURNING" : "LOADING",x-2*s,h*.369f,56,white,true);
            Text(deploymentBadge==null ? "TO MENU" : "MISSION",x-2*s,h*.471f,56,white,true);
            Box(x,h*.902f,end-x,2*s,dim);
            GUI.color=old;
            return;
        }
        Text(badge,x+35*s,h*.284f,14,amber,true);
        Text(building ? "BUILDING" : count==total && ready ? "STARTING" : "PREPARING",
            x-2*s,h*.369f,56,white,true);
        Text(building ? "OVERLAYS" : destination,x-2*s,h*.471f,56,white,true);
        Color status=ready && !building && !fallback ? mint : amber;
        Box(x,h*.568f-3*s,6*s,6*s,status);
        Text(building ? "COMPILING" : fallback ? "DISC READ" : ready ? "CACHE READY" : "PRECACHING",
             x+14*s,h*.568f,12,status,true);
        Box(x+113*s,h*.568f-5*s,s,10*s,dim);
        bool measured=building && moduleTotal>0;
        Text(building ? (measured && moduleCount==moduleTotal ? "VERIFYING MODULES" : "PREPARING CODE") :
            count==total ? (briefing ? "BRIEFING LOADED" : "MAP DATA LOADED") : count==0 ? "STAGING DATA" :
            briefing ? "READING BRIEFING" : "READING MAP DATA",x+126*s,h*.568f,12,hint);
        if (building) {
            Text("ELAPSED",x,.645f*h,12,hint);
            Text(buildTime,x+106*s,.645f*h,14,white,true);
            if (measured) {
                Text("MODULES",x+216*s,.645f*h,12,hint);
                Text(moduleCounter,x+298*s,.645f*h,14,white,true);
                Text(modulePercent,x+434*s,.645f*h,14,amber,true);
            }
            if (buildSeconds>=10 && measured && moduleCount<moduleTotal)
                Text("FIRST BUILD CAN TAKE SEVERAL MINUTES",x,.698f*h,11,hint);
        }
        // One scale per visit. Never animate or switch the bar's units
        // when a compiler starts, finishes, or reports no pair count.
        Text("SECTOR READS",x,.871f*h,12,hint);
        Text(counter,x+106*s,.871f*h,13,amber,true);
        Text(percent,end,.862f*h,25,white,true,true);
        float width=(end-x)/20f, progress=20f*count/total;
        for (int j=0;j<20;j++) {
            float pos=x+j*width, bar=width-Mathf.Max(1,1.8f*s);
            Box(pos,h*.902f,bar,8*s,dim);
            float fill=Mathf.Clamp01(progress-j);
            if (fill>0) Box(pos,h*.902f,bar*fill,8*s,
                Color.Lerp(new Color32(201,114,46,255),amber,j/13f));
        }
        GUI.color=old;
        if (count==total && !building) session.PresentedLoading(visit);
    }
    public void Close(AC1Session session) {
        if (showing!=0) session?.ShowLoading(0);
        if (map) Object.Destroy(map);
    }
}
