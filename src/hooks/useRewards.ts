import { useState, useEffect, useMemo } from 'react';
import { supabase } from '@/integrations/supabase/client';
import { useToast } from '@/hooks/use-toast';
import { broadcastCoins } from '@/utils/coinSync';
import { realtimeChannel } from '@/lib/realtime';
import { onResync, resyncOnReconnect } from '@/lib/resync';
import { sendParentNote } from '@/hooks/useParentNotes';

export interface Reward {
  id: string;
  child_id: string;
  name: string;
  description?: string;
  cost: number;
  image_url?: string;
  is_active: boolean;
  created_at: string;
  updated_at: string;
}

/**
 * Lifecycle of a reward request:
 *   pending  -> child asked, parent hasn't answered
 *   approved -> parent said yes, stars deducted (legacy rows use 'completed')
 *   denied   -> parent said not now; row is kept so the child sees the outcome
 *   refunded -> parent undid a redemption; stars went back to the child
 */
export type PurchaseStatus = 'pending' | 'approved' | 'denied' | 'completed' | 'refunded';

export interface RewardPurchase {
  id: string;
  child_id: string;
  reward_id: string;
  coins_spent: number;
  purchased_at: string;
  status: PurchaseStatus | string;
}

export { isApprovedStatus } from '@/lib/rewardStatus';

/**
 * The star functions raise fixed codes (see 20260925035254_atomic_stars.sql).
 * Turn them into a sentence a parent can act on.
 */
export const starErrorMessage = (error: unknown): string => {
  const e = error as { message?: string; details?: string } | null;
  const msg = e?.message ?? '';
  if (msg.includes('not_enough_stars')) {
    const have = Number(e?.details);
    return Number.isFinite(have)
      ? `Not enough stars yet: only ${have} saved.`
      : 'Not enough stars for that yet.';
  }
  if (msg.includes('already_handled')) return 'This was already handled.';
  if (msg.includes('reward_not_found')) return 'That reward is no longer in the shop.';
  return "Couldn't save that. Please try again.";
};

export const isAlreadyHandled = (error: unknown) =>
  error instanceof Error && error.message === starErrorMessage({ message: 'already_handled' });

type StarResult = { purchase: RewardPurchase; balance: number };

/**
 * Approve a pending request. One database call checks the balance, flips the
 * status and takes the stars together, so a dropped request can't leave it
 * approved but unpaid, and two parents tapping Approve can't both succeed.
 * Shared by every parent surface so there is exactly one deduction path.
 */
export const approveRewardPurchase = async (purchaseId: string) => {
  const { data, error } = await supabase.rpc('approve_reward_purchase', { p_purchase_id: purchaseId });
  if (error) throw new Error(starErrorMessage(error));
  const { purchase, balance } = data as unknown as StarResult;
  // Show the new balance everywhere now, not when realtime gets round to it.
  broadcastCoins({ childId: purchase.child_id, balance });
  return purchase;
};

/**
 * Undo a redemption: the stars go back to the child and the reward leaves
 * their "Mine" shelf. The row is kept as 'refunded' so star history still adds
 * up. Status and refund happen together, so a double-tap can't refund twice.
 */
export const refundRewardPurchase = async (purchaseId: string) => {
  const { data, error } = await supabase.rpc('refund_reward_purchase', { p_purchase_id: purchaseId });
  if (error) throw new Error(starErrorMessage(error));
  const { purchase, balance } = data as unknown as StarResult;
  broadcastCoins({ childId: purchase.child_id, balance });
  return purchase;
};

/**
 * Decline a pending request. The row is kept as 'denied' so the child sees it.
 * An optional note tells the child why; it shows on their screen once.
 */
export const denyRewardPurchase = async (purchaseId: string, note?: string, rewardName?: string | null) => {
  const { data, error } = await supabase
    .from('reward_purchases')
    .update({ status: 'denied' })
    .eq('id', purchaseId)
    .eq('status', 'pending')
    .select()
    .maybeSingle();
  if (error) throw error;
  if (!data) throw new Error(starErrorMessage({ message: 'already_handled' }));
  await sendParentNote(data.child_id, note, { kind: 'reward_denied', purchaseId, rewardName });
  return data as RewardPurchase;
};

/** A reward a child asked for that a grown-up has not answered yet. */
export interface PendingRewardAsk {
  purchaseId: string;
  childId: string;
  rewardName: string;
  coins: number;
}

/** Every unanswered reward ask for these children, newest first (the Alerts sheet and the dashboard's "Waiting for you"). */
export const fetchPendingRewardAsks = async (childIds: string[]): Promise<PendingRewardAsk[]> => {
  if (childIds.length === 0) return [];
  const { data: purchases, error } = await supabase
    .from('reward_purchases')
    .select('id, child_id, reward_id, coins_spent')
    .in('child_id', childIds)
    .eq('status', 'pending')
    .order('purchased_at', { ascending: false });
  if (error) throw error;
  if (!purchases || purchases.length === 0) return [];
  const rewardIds = [...new Set(purchases.map(p => p.reward_id))];
  const { data: rewards } = await supabase.from('rewards').select('id, name').in('id', rewardIds);
  const names = new Map((rewards || []).map(r => [r.id, r.name]));
  return purchases.map(p => ({
    purchaseId: p.id,
    childId: p.child_id,
    rewardName: names.get(p.reward_id) || 'Reward',
    coins: p.coins_spent,
  }));
};

export const useRewards = (childId?: string) => {
  // Every reward, including removed ones: a removed reward's name still
  // labels what the child already got. `rewards` below is the live shop.
  const [allRewards, setAllRewards] = useState<Reward[]>([]);
  const rewards = useMemo(
    () => allRewards.filter(r => r.is_active).sort((a, b) => a.cost - b.cost),
    [allRewards],
  );
  const [purchases, setPurchases] = useState<RewardPurchase[]>([]);
  const [loading, setLoading] = useState(false);
  const { toast } = useToast();

  const fetchRewards = async () => {
    if (!childId) return;
    
    try {
      setLoading(true);
      const { data, error } = await supabase
        .from('rewards')
        .select('*')
        .eq('child_id', childId)
        .order('cost', { ascending: true });

      if (error) throw error;
      setAllRewards(data || []);
    } catch (error) {
      // Keep what was loaded; this also runs quietly in the background.
      console.error('Error fetching rewards:', error);
    } finally {
      setLoading(false);
    }
  };

  const fetchPurchases = async () => {
    if (!childId) return;
    
    try {
      const { data, error } = await supabase
        .from('reward_purchases')
        .select('*')
        .eq('child_id', childId)
        .order('purchased_at', { ascending: false });

      if (error) throw error;
      setPurchases(data || []);
    } catch (error) {
      console.error('Error fetching purchases:', error);
    }
  };

  const addReward = async (rewardData: Omit<Reward, 'id' | 'created_at' | 'updated_at'>) => {
    try {
      const { data, error } = await supabase
        .from('rewards')
        .insert([rewardData])
        .select()
        .single();

      if (error) throw error;

      setAllRewards(prev => prev.some(r => r.id === data.id) ? prev : [...prev, data]);
      toast({
        title: "Reward added",
      });
      return data;
    } catch (error) {
      console.error('Error adding reward:', error);
      toast({
        title: "Couldn't add the reward",
        description: "Please try again.",
        variant: "destructive",
      });
      throw error;
    }
  };

  const updateReward = async (id: string, updates: Partial<Reward>) => {
    try {
      const { data, error } = await supabase
        .from('rewards')
        .update(updates)
        .eq('id', id)
        .select()
        .single();

      if (error) throw error;
      
      setAllRewards(prev => prev.map(reward => 
        reward.id === id ? { ...reward, ...data } : reward
      ));
      
      toast({
        title: "Reward saved",
      });
      return data;
    } catch (error) {
      console.error('Error updating reward:', error);
      toast({
        title: "Couldn't save the reward",
        description: "Please try again.",
        variant: "destructive",
      });
      throw error;
    }
  };

  const deleteReward = async (id: string) => {
    try {
      const { error } = await supabase
        .from('rewards')
        .update({ is_active: false })
        .eq('id', id);

      if (error) throw error;
      
      // Asks for it can't be approved any more: answer them, so they stop
      // holding the child's stars and waiting in the parent's alerts.
      const { data: declined } = await supabase
        .from('reward_purchases')
        .update({ status: 'denied' })
        .eq('reward_id', id)
        .eq('status', 'pending')
        .select();
      if (declined?.length) {
        setPurchases(prev => prev.map(p => declined.find(d => d.id === p.id) ?? p));
      }

      setAllRewards(prev => prev.map(reward => reward.id === id ? { ...reward, is_active: false } : reward));
      toast({
        title: "Reward removed",
      });
    } catch (error) {
      console.error('Error deleting reward:', error);
      toast({
        title: "Couldn't remove the reward",
        description: "Please try again.",
        variant: "destructive",
      });
      throw error;
    }
  };

  const purchaseReward = async (rewardId: string, coinsSpent: number, status?: string) => {
    try {
      const { data, error } = await supabase
        .from('reward_purchases')
        .insert([{
          child_id: childId!,
          reward_id: rewardId,
          coins_spent: coinsSpent,
          status: status || 'completed',
        }])
        .select()
        .single();

      if (error) throw error;

      setPurchases(prev => prev.some(p => p.id === data.id) ? prev : [data, ...prev]);
      return data;
    } catch (error) {
      console.error('Error purchasing reward:', error);
      toast({
        title: "Couldn't ask for the reward",
        description: "Please try again.",
        variant: "destructive",
      });
      throw error;
    }
  };

  const approvePurchase = async (purchaseId: string) => {
    const updated = await approveRewardPurchase(purchaseId);
    setPurchases(prev => prev.map(p => p.id === purchaseId ? updated : p));
    return updated;
  };

  const denyPurchase = async (purchaseId: string, note?: string, rewardName?: string | null) => {
    const updated = await denyRewardPurchase(purchaseId, note, rewardName);
    setPurchases(prev => prev.map(p => p.id === purchaseId ? updated : p));
    return updated;
  };

  const unredeemPurchase = async (purchaseId: string) => {
    const updated = await refundRewardPurchase(purchaseId);
    setPurchases(prev => prev.map(p => p.id === purchaseId ? updated : p));
    return updated;
  };

  /**
   * Parent redeems on the child's behalf: one database call records an
   * approved purchase and takes the stars, after checking the balance.
   */
  const redeemForChild = async (rewardId: string) => {
    const { data, error } = await supabase.rpc('redeem_reward_for_child', { p_reward_id: rewardId });
    if (error) throw new Error(starErrorMessage(error));
    const { purchase, balance } = data as unknown as StarResult;
    setPurchases(prev => prev.some(p => p.id === purchase.id) ? prev : [purchase, ...prev]);
    broadcastCoins({ childId: purchase.child_id, balance });
    return purchase;
  };

  useEffect(() => {
    if (childId) {
      fetchRewards();
      fetchPurchases();
    }
  }, [childId]);

  // Keep rewards and purchases live so the child's shop reflects new rewards,
  // price changes and approve/deny the moment the parent acts, and the
  // parent's pending list clears when the other parent handles a request.
  useEffect(() => {
    if (!childId) return;
    const channel = realtimeChannel(`reward-purchases-${childId}`)
      .on(
        'postgres_changes',
        { event: '*', schema: 'public', table: 'rewards', filter: `child_id=eq.${childId}` },
        payload => {
          if (payload.eventType === 'DELETE') return; // removal is a soft delete (is_active=false)
          const row = payload.new as Reward;
          setAllRewards(prev => [...prev.filter(r => r.id !== row.id), row]);
        },
      )
      .on(
        'postgres_changes',
        { event: '*', schema: 'public', table: 'reward_purchases', filter: `child_id=eq.${childId}` },
        payload => {
          if (payload.eventType === 'DELETE') {
            const oldId = (payload.old as { id?: string })?.id;
            if (oldId) setPurchases(prev => prev.filter(p => p.id !== oldId));
            return;
          }
          const row = payload.new as RewardPurchase;
          setPurchases(prev => {
            const exists = prev.some(p => p.id === row.id);
            const next = exists ? prev.map(p => (p.id === row.id ? row : p)) : [row, ...prev];
            return next.sort((a, b) => b.purchased_at.localeCompare(a.purchased_at));
          });
        },
      )
      .subscribe(resyncOnReconnect());
    // Answers and new rewards that arrived while the connection was down.
    const stopResync = onResync(() => {
      fetchRewards();
      fetchPurchases();
    });
    return () => {
      supabase.removeChannel(channel);
      stopResync();
    };
  }, [childId]);

  return {
    rewards,
    /** Every reward, including removed ones (for naming past purchases). */
    allRewards,
    purchases,
    loading,
    addReward,
    updateReward,
    deleteReward,
    purchaseReward,
    approvePurchase,
    denyPurchase,
    unredeemPurchase,
    redeemForChild,
    refetch: () => {
      fetchRewards();
      fetchPurchases();
    },
  };
};