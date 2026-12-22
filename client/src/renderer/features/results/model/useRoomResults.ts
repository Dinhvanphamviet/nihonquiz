import { useCallback, useEffect, useRef, useState } from "react";
import { useExamGateway } from "@/features/exam/model/gateway";
import { isPreviewExam } from "@/features/exam/model/previewAdapter";
import type { RoomDetails } from "@/features/exam/model/types";
import type { RoomResult as RoomResultDto } from "@shared/models";
export function useRoomResults(examId:string) {
  const api = useExamGateway();
  const [details,setDetails]=useState<RoomDetails|null>(null);
  const [results,setResults]=useState<RoomResultDto[]>([]);
  const [loading,setLoading]=useState(true);
  const [error,setError]=useState("");
  const generation=useRef(0);
  const preview = isPreviewExam(examId);
  const ready = useRef(preview);
  const [statusRetry, setStatusRetry] = useState(0);
  const reload=useCallback(async()=>{
    if (!ready.current) { setStatusRetry(value => value + 1); return; }
    const request=++generation.current;setLoading(true);setError("");
    try {
      const next=await api.getRoomDetails(examId);
      if(request!==generation.current)return;
      if(next.room.status!=="finished") { setDetails(next); setResults([]); return; }
      const all: RoomResultDto[] = [];
      const seen = new Set<number>();
      const incomplete = "Kết quả phòng chưa đầy đủ. Vui lòng tải lại.";
      for (let offset = 0; ;) {
        const page = await api.getRoomResults(examId, offset);
        if (request !== generation.current) return;
        if (page.offset !== offset || page.items.length > page.limit ||
          (page.has_more && page.items.length === 0)) throw new Error(incomplete);
        for (const result of page.items) {
          if (result.exam_id !== next.room.exam_id || seen.has(result.user_id)) throw new Error(incomplete);
          seen.add(result.user_id);
          all.push(result);
        }
        if (all.length > next.room.member_count ||
          (page.has_more && all.length === next.room.member_count)) throw new Error(incomplete);
        if (!page.has_more) break;
        offset += page.items.length;
      }
      if (all.length !== next.room.member_count) throw new Error(incomplete);
      setDetails(next);
      setResults(all.sort((a, b) => b.correct_count - a.correct_count || a.user_id - b.user_id));
    } catch(e){if(request===generation.current)setError(e instanceof Error?e.message:"Không thể tải kết quả phòng.");}
    finally{if(request===generation.current)setLoading(false);}
  },[examId,api]);
  useEffect(() => {
    setDetails(null); setResults([]); setLoading(true); setError("");
    let alive = true, connectionRevision = 0, authRevision = 0;
    let connected = preview, authenticated = preview, userId: number | null = null;
    ready.current = preview;
    function syncReady() {
      if (!alive) return;
      const next = connected && authenticated;
      const wasReady = ready.current;
      ready.current = next;
      if (!next) {
        ++generation.current;
        setDetails(null); setResults([]); setLoading(false);
        setError("Đang chờ kết nối và phiên đăng nhập. Kết quả sẽ tự tải lại khi kết nối được khôi phục.");
      } else if (!wasReady) void reload();
    }
    const unsubscribe = api.subscribeRoomChanges(id => { if (id === examId) void reload(); });
    const offConnection = preview ? undefined : window.desktop.onConnectionStatus(status => {
      ++connectionRevision;
      connected = status.state === "connected";
      syncReady();
    });
    const offAuth = preview ? undefined : window.desktop.onAuthState(state => {
      ++authRevision;
      const nextUser = state.user?.id ?? null;
      if (userId !== nextUser) { authenticated = false; syncReady(); }
      userId = nextUser;
      authenticated = state.status === "authenticated";
      syncReady();
    });
    if (preview) void reload();
    else void Promise.all([window.desktop.getConnectionStatus(), window.desktop.getAuthState()])
      .then(([status, auth]) => {
        if (!alive) return;
        if (connectionRevision === 0) connected = status.state === "connected";
        if (authRevision === 0) { authenticated = auth.status === "authenticated"; userId = auth.user?.id ?? null; }
        syncReady();
      }).catch(() => { if (alive && !ready.current) syncReady(); });
    return () => {
      alive = false; ready.current = false; ++generation.current;
      unsubscribe(); offConnection?.(); offAuth?.();
    };
  }, [examId, reload, api, preview, statusRetry]);
  return {details,results,loading,error,reload};
}
