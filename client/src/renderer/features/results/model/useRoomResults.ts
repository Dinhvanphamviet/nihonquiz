import { useCallback, useEffect, useRef, useState } from "react";
import { useExamGateway } from "@/features/exam/model/gateway";
import type { RoomDetails } from "@/features/exam/model/types";
import type { RoomResult as RoomResultDto } from "@shared/models";
export function useRoomResults(examId:string) {
  const api = useExamGateway();
  const [details,setDetails]=useState<RoomDetails|null>(null);
  const [results,setResults]=useState<RoomResultDto[]>([]);
  const [loading,setLoading]=useState(true);
  const [error,setError]=useState("");
  const generation=useRef(0);
  const reload=useCallback(async()=>{
    const request=++generation.current;setLoading(true);setError("");setResults([]);setDetails(null);
    try {
      const next=await api.getRoomDetails(examId);
      if(request!==generation.current)return;
      setDetails(next);
      if(next.room.status!=="finished")return;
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
      setResults(all.sort((a, b) => b.correct_count - a.correct_count || a.user_id - b.user_id));
    } catch(e){if(request===generation.current)setError(e instanceof Error?e.message:"Không thể tải kết quả phòng.");}
    finally{if(request===generation.current)setLoading(false);}
  },[examId,api]);
  useEffect(()=>{const unsubscribe=api.subscribeRoomChanges(id=>{if(id===examId)void reload();});void reload();return()=>{generation.current++;unsubscribe();};},[examId,reload,api]);
  return {details,results,loading,error,reload};
}
