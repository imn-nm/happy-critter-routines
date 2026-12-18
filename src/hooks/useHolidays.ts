import { useQuery, useMutation, useQueryClient } from '@tanstack/react-query';
import { supabase } from '@/integrations/supabase/client';
import { Tables } from '@/integrations/supabase/types';
import { toast } from 'sonner';
import { useHousehold } from '@/hooks/useHousehold';
import { scheduleCalendarAutoSync } from '@/utils/calendarAutoSync';

export type Holiday = Tables<'holidays'>;

export interface CreateHolidayData {
  child_id: string;
  date: string;
  end_date?: string | null;
  name: string;
  description?: string;
  color?: string;
  is_no_school?: boolean;
}

export interface UpdateHolidayData {
  name?: string;
  description?: string;
  color?: string;
  is_no_school?: boolean;
  date?: string;
  end_date?: string | null;
}

export const useHolidays = (childId?: string) => {
  const queryClient = useQueryClient();
  const { household } = useHousehold();

  // Fetch all holidays for a child
  const { data: holidays, isLoading, error, refetch } = useQuery({
    queryKey: ['holidays', childId],
    queryFn: async () => {
      if (!childId) return [];

      const { data, error } = await supabase
        .from('holidays')
        .select('*')
        .eq('child_id', childId)
        .order('date', { ascending: true });

      if (error) throw error;
      return data as Holiday[];
    },
    enabled: !!childId,
  });

  // Fetch holidays for a specific date range
  const fetchHolidaysInRange = async (childId: string, startDate: string, endDate: string) => {
    const { data, error } = await supabase
      .from('holidays')
      .select('*')
      .eq('child_id', childId)
      .gte('date', startDate)
      .lte('date', endDate)
      .order('date', { ascending: true });

    if (error) throw error;
    return data as Holiday[];
  };

  // Create a new holiday
  const createHolidayMutation = useMutation({
    mutationFn: async (holidayData: CreateHolidayData) => {
      const { data, error } = await supabase
        .from('holidays')
        .insert([holidayData])
        .select()
        .single();

      if (error) throw error;
      return data;
    },
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['holidays'] });
      scheduleCalendarAutoSync(household?.id);
      toast.success('Holiday added successfully!');
    },
    onError: (error) => {
      console.error('Error creating holiday:', error);
      toast.error("Couldn't add the holiday. Please try again.");
    },
  });

  // Update a holiday
  const updateHolidayMutation = useMutation({
    mutationFn: async ({ id, updates }: { id: string; updates: UpdateHolidayData }) => {
      const { data, error } = await supabase
        .from('holidays')
        .update(updates)
        .eq('id', id)
        .select()
        .single();

      if (error) throw error;
      return data;
    },
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['holidays'] });
      scheduleCalendarAutoSync(household?.id);
      toast.success('Holiday updated successfully!');
    },
    onError: (error) => {
      console.error('Error updating holiday:', error);
      toast.error("Couldn't update the holiday. Please try again.");
    },
  });

  // Delete a holiday
  const deleteHolidayMutation = useMutation({
    mutationFn: async (id: string) => {
      const { error } = await supabase
        .from('holidays')
        .delete()
        .eq('id', id);

      if (error) throw error;
    },
    onSuccess: () => {
      queryClient.invalidateQueries({ queryKey: ['holidays'] });
      scheduleCalendarAutoSync(household?.id);
      toast.success('Holiday deleted successfully!');
    },
    onError: (error) => {
      console.error('Error deleting holiday:', error);
      toast.error("Couldn't delete the holiday. Please try again.");
    },
  });

  // Helper function to check if a date is a holiday. Supports ranges via end_date.
  const isHoliday = (date: string): Holiday | undefined => {
    return holidays?.find(h => {
      const end = h.end_date || h.date;
      return date >= h.date && date <= end;
    });
  };

  // Helper function to get holidays whose range overlaps a specific month
  const getHolidaysForMonth = (year: number, month: number): Holiday[] => {
    if (!holidays) return [];

    const startDate = new Date(year, month, 1);
    const endDate = new Date(year, month + 1, 0);

    const startDateStr = startDate.toISOString().split('T')[0];
    const endDateStr = endDate.toISOString().split('T')[0];

    return holidays.filter(h => {
      const end = h.end_date || h.date;
      return h.date <= endDateStr && end >= startDateStr;
    });
  };

  return {
    holidays,
    isLoading,
    error,
    refetch,
    fetchHolidaysInRange,
    createHoliday: createHolidayMutation.mutate,
    updateHoliday: updateHolidayMutation.mutate,
    deleteHoliday: deleteHolidayMutation.mutate,
    isCreating: createHolidayMutation.isPending,
    isUpdating: updateHolidayMutation.isPending,
    isDeleting: deleteHolidayMutation.isPending,
    isHoliday,
    getHolidaysForMonth,
  };
};
